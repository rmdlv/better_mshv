/* Better MSHV automatic UTC synchronization
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvtimesync.h"

#include <cmath>
#include <QCheckBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QNetworkDatagram>
#include <QPlainTextEdit>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSpinBox>
#include <QUrl>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <time.h>
#endif

namespace
{
constexpr qint64 ntpEpoch = 2208988800LL;
constexpr double fractionScale = 4294967296.0;
constexpr int attemptTimeoutMs = 2500;

qint64 uptimeMs()
{
#ifdef Q_OS_WIN
    return qint64(::GetTickCount64());
#elif defined(Q_OS_LINUX) && defined(CLOCK_BOOTTIME)
    timespec time = {};
    if (::clock_gettime(CLOCK_BOOTTIME,&time) == 0) return time.tv_sec*1000LL+time.tv_nsec/1000000;
    return -1;
#else
    return -1;
#endif
}

struct Server
{
    QString host;
    quint16 port;
};

Server serverFromText(const QString &text)
{
    if (!QHostAddress(text).isNull()) return {text,123};
    const QUrl url(QStringLiteral("ntp://")+text,QUrl::StrictMode);
    const int port = url.port(123);
    if (!url.isValid() || url.host().isEmpty() || !url.path().isEmpty() || !url.userInfo().isEmpty()
            || url.hasQuery() || url.hasFragment() || port < 1 || port > 65535)
        return {};
    return {url.host(),static_cast<quint16>(port)};
}

quint64 requestStamp(qint64 ms)
{
    const qint64 fractionMs = (ms%1000+1000)%1000;
    const quint32 seconds = static_cast<quint32>((ms-fractionMs)/1000+ntpEpoch);
    const quint32 fraction = static_cast<quint32>(fractionMs*fractionScale/1000.0);
    // Keep an unpredictable request identifier within the clock's sub-millisecond precision.
    return (quint64(seconds)<<32) | (fraction&~quint32(4095)) | QRandomGenerator::global()->bounded(4096u);
}

double timestampMs(quint64 stamp,qint64 referenceMs)
{
    // Unfold the 32-bit NTP seconds relative to the client's current era.
    const qint64 referenceSeconds = referenceMs/1000+ntpEpoch;
    const qint32 secondsAway = static_cast<qint32>(quint32(stamp>>32)-quint32(referenceSeconds));
    return (referenceSeconds+secondsAway-ntpEpoch)*1000.0+quint32(stamp)*1000.0/fractionScale;
}
}

HvTimeSync::HvTimeSync(const QString &settingsPath,QWidget *parent)
    : QDialog(parent), state(settingsPath,QSettings::IniFormat)
{
    setObjectName("ntpSettingsDialog");
    setWindowTitle(tr("Time Synchronization"));
    servers << "time.cloudflare.com";

    enabled = new QCheckBox(tr("Synchronize automatically"),this);
    systemClock = new QCheckBox(tr("Update the Windows clock when permitted"),this);
    systemClock->setObjectName("ntpWindowsClock");
    interval = new QSpinBox(this);
    interval->setRange(1,1440);
    interval->setSuffix(tr(" min"));
    serverEditor = new QPlainTextEdit(this);
    serverEditor->setObjectName("ntpServers");
    serverEditor->setAccessibleName(tr("NTP servers"));
    serverEditor->setPlaceholderText(tr("One server per line, optionally with a port."));
    serverEditor->setFixedHeight(95);
    status = new QLabel(this);
    status->setWordWrap(true);
    lastResult = new QLabel(this);
    lastResult->setWordWrap(true);
    clockStatus = new QLabel(this);
    clockStatus->setWordWrap(true);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);

    auto *layout = new QFormLayout(this);
    layout->addRow(enabled);
#ifdef Q_OS_WIN
    layout->addRow(systemClock);
#else
    systemClock->hide();
#endif
    layout->addRow(tr("Check interval"),interval);
    layout->addRow(tr("NTP servers"),serverEditor);
    layout->addRow(status);
    layout->addRow(lastResult);
    layout->addRow(clockStatus);
    layout->addRow(buttons);
    setMinimumWidth(390);

    cycle.setSingleShot(true);
    timeout.setSingleShot(true);
    connect(&cycle,&QTimer::timeout,this,&HvTimeSync::startCycle);
    connect(&timeout,&QTimer::timeout,this,&HvTimeSync::tryNextServer);
    connect(&socket,&QUdpSocket::readyRead,this,&HvTimeSync::readReplies);
    connect(buttons,&QDialogButtonBox::accepted,this,&HvTimeSync::apply);
    connect(buttons,&QDialogButtonBox::rejected,this,&HvTimeSync::reject);
    showSettings();
}

HvTimeSync::~HvTimeSync()
{
    stopAttempt();
}

void HvTimeSync::LoadSettings(const QString &settings)
{
    const auto parts = state.value("configuration",settings).toString().split('#');
    if (parts.size() >= 3)
    {
        syncEnabled = parts.at(0) == "1";
        bool ok = false;
        const int minutes = parts.at(1).toInt(&ok);
        if (ok) intervalMinutes = qBound(interval->minimum(),minutes,interval->maximum());
        servers = parts.at(2).split(',',Qt::SkipEmptyParts);
        if (servers.isEmpty()) servers << "time.cloudflare.com";
        updateWindowsClock = parts.value(3) == "1";
    }
    showSettings();
}

QString HvTimeSync::SaveSettings() const
{
    return QString("%1#%2#%3#%4").arg(syncEnabled).arg(intervalMinutes).arg(servers.join(',')).arg(updateWindowsClock);
}

qint64 HvTimeSync::RestoreCorrection()
{
    const qint64 savedUptime = state.value("uptimeMs",-1).toLongLong();
    const qint64 uptime = uptimeMs();
    if (!syncEnabled || savedUptime < 0 || uptime < savedUptime) return 0;
    const qint64 wallElapsed = QDateTime::currentMSecsSinceEpoch()-state.value("wallUtcMs").toLongLong();
    // Drop the saved offset if the boot clock and the wall clock no longer agree on elapsed time.
    if (std::abs(wallElapsed-(uptime-savedUptime)) > 250) return 0;
    const qint64 offset = state.value("correctionMs").toLongLong();
    if (offset != 0)
        clockStatus->setText(tr("Restored the saved correction of %1 ms.").arg(offset));
    return offset;
}

void HvTimeSync::showSettings()
{
    enabled->setChecked(syncEnabled);
    systemClock->setChecked(updateWindowsClock);
    interval->setValue(intervalMinutes);
    serverEditor->setPlainText(servers.join('\n'));
}

void HvTimeSync::Start()
{
    cycle.stop();
    stopAttempt();
    if (syncEnabled) cycle.start(0);
    else
    {
        status->setText(tr("Automatic synchronization is off."));
        emit OffsetMeasured(0);
    }
}

void HvTimeSync::apply()
{
    const auto list = serverEditor->toPlainText().split(QRegularExpression("[,;\\s]+"),Qt::SkipEmptyParts);
    QStringList entries;
    for (const auto &entry : list)
    {
        if (serverFromText(entry).host.isEmpty())
        {
            status->setText(tr("Invalid NTP server %1").arg(entry));
            return;
        }
        if (!entries.contains(entry,Qt::CaseInsensitive)) entries.append(entry);
    }
    if (enabled->isChecked() && entries.isEmpty())
    {
        status->setText(tr("Enter at least one NTP server."));
        return;
    }
    const bool changed = syncEnabled != enabled->isChecked() || intervalMinutes != interval->value()
                         || servers != entries || updateWindowsClock != systemClock->isChecked();
    syncEnabled = enabled->isChecked();
    intervalMinutes = interval->value();
    servers = entries;
    updateWindowsClock = systemClock->isChecked();
    state.setValue("configuration",SaveSettings());
    state.sync();
    if (changed) Start();
    accept();
}

void HvTimeSync::reject()
{
    showSettings();
    QDialog::reject();
}

qint64 HvTimeSync::ApplyCorrection(qint64 milliseconds)
{
    if (!syncEnabled)
    {
        clockStatus->setText(tr("Using the system clock."));
        rememberCorrection(0);
        return 0;
    }
#ifdef Q_OS_WIN
    if (updateWindowsClock && milliseconds != 0)
    {
        const QDateTime utc = QDateTime::currentDateTimeUtc().addMSecs(milliseconds);
        const QDate date = utc.date();
        const QTime time = utc.time();
        // SetSystemTime uses the clock privilege already assigned to this process.
        const SYSTEMTIME target = {WORD(date.year()),WORD(date.month()),0,WORD(date.day()),
                                   WORD(time.hour()),WORD(time.minute()),WORD(time.second()),WORD(time.msec())};
        if (utc.isValid() && ::SetSystemTime(&target))
        {
            clockStatus->setText(tr("Windows clock updated."));
            rememberCorrection(0);
            return 0;
        }
        clockStatus->setText(tr("Windows clock update failed. Correction applied in Better MSHV."));
        rememberCorrection(milliseconds);
        return milliseconds;
    }
#endif
    clockStatus->setText(tr("Correction applied in Better MSHV."));
    rememberCorrection(milliseconds);
    return milliseconds;
}

void HvTimeSync::rememberCorrection(qint64 milliseconds)
{
    state.setValue("wallUtcMs",QDateTime::currentMSecsSinceEpoch());
    state.setValue("uptimeMs",uptimeMs());
    state.setValue("correctionMs",milliseconds);
    state.sync();
}

void HvTimeSync::stopAttempt()
{
    timeout.stop();
    if (lookupId >= 0) QHostInfo::abortHostLookup(lookupId);
    lookupId = -1;
    transmitStamp = 0;
    socket.abort();
}

void HvTimeSync::startCycle()
{
    nextServer = 0;
    tryNextServer();
}

void HvTimeSync::tryNextServer()
{
    stopAttempt();
    if (nextServer >= servers.size())
    {
        status->setText(tr("No NTP server replied. The next check is in %1 min.").arg(intervalMinutes));
        scheduleNext();
        return;
    }

    currentServer = servers.at(nextServer++);
    const auto server = serverFromText(currentServer);
    requestedPort = server.port;
    status->setText(tr("Checking %1…").arg(currentServer));
    timeout.start(attemptTimeoutMs);
    const QHostAddress address(server.host);
    if (address.isNull())
        lookupId = QHostInfo::lookupHost(server.host,this,SLOT(hostResolved(QHostInfo)));
    else
        sendRequest(address);
}

void HvTimeSync::hostResolved(const QHostInfo &result)
{
    if (result.lookupId() != lookupId) return;
    lookupId = -1;
    const auto addresses = result.addresses();
    if (result.error() != QHostInfo::NoError || addresses.isEmpty())
    {
        tryNextServer();
        return;
    }
    // Prefer IPv4 on dual-stack hosts, where an IPv6 route is not always available.
    for (const auto &address : addresses)
    {
        if (address.protocol() == QAbstractSocket::IPv4Protocol)
        {
            sendRequest(address);
            return;
        }
    }
    sendRequest(addresses.first());
}

void HvTimeSync::sendRequest(const QHostAddress &address)
{
    requestedAddress = address;
    QByteArray request(48,'\0');
    request[0] = 0x23; // NTPv4 client mode
    sentUtcMs = QDateTime::currentMSecsSinceEpoch();
    transmitStamp = requestStamp(sentUtcMs);
    qToBigEndian(transmitStamp,request.data()+40);
    flight.start();
    if (socket.writeDatagram(request,address,requestedPort) != request.size())
    {
        timeout.start(1);
        return;
    }
    timeout.start(attemptTimeoutMs);
}

void HvTimeSync::readReplies()
{
    while (socket.hasPendingDatagrams())
    {
        const auto packet = socket.receiveDatagram();
        const double elapsedMs = flight.isValid() ? flight.nsecsElapsed()*0.000001 : 0.0;
        const QByteArray data = packet.data();
        if (transmitStamp == 0 || data.size() < 48 || packet.senderPort() != requestedPort
                || !packet.senderAddress().isEqual(requestedAddress,QHostAddress::ConvertV4MappedToIPv4)) continue;
        const unsigned flags = static_cast<unsigned char>(data.at(0));
        const int version = (flags>>3)&7;
        if ((flags&7) != 4 || (version != 3 && version != 4)
                || qFromBigEndian<quint64>(data.constData()+24) != transmitStamp) continue;
        const unsigned stratum = static_cast<unsigned char>(data.at(1));
        if (stratum == 0 || stratum > 15 || (flags>>6) == 3)
        {
            tryNextServer();
            return;
        }
        const quint64 receive = qFromBigEndian<quint64>(data.constData()+32);
        const quint64 transmit = qFromBigEndian<quint64>(data.constData()+40);
        if (receive == 0 || transmit == 0) continue;
        const double t2 = timestampMs(receive,sentUtcMs);
        const double t3 = timestampMs(transmit,sentUtcMs);
        if (t3 < t2 || t3-t2 > elapsedMs+1.0) continue;
        const qint64 receivedUtcMs = QDateTime::currentMSecsSinceEpoch();
        if (std::abs(receivedUtcMs-sentUtcMs-elapsedMs) > 100.0)
        {
            tryNextServer();
            return;
        }

        // RFC 5905: offset is the mean of the two one-way time differences.
        const qint64 offset = qRound64(((t2-sentUtcMs)+(t3-sentUtcMs-elapsedMs))/2.0);
        const QString when = QDateTime::fromMSecsSinceEpoch(receivedUtcMs+offset,Qt::UTC).toString("dd.MM.yyyy hh:mm:ss");
        lastResult->setText(tr("Last success %1 UTC via %2, correction %3 ms").arg(when,currentServer).arg(offset));
        status->setText(tr("The next NTP check is in %1 min.").arg(intervalMinutes));
        stopAttempt();
        scheduleNext();
        emit OffsetMeasured(offset);
        return;
    }
}

void HvTimeSync::scheduleNext()
{
    if (syncEnabled) cycle.start(intervalMinutes*60000);
}
