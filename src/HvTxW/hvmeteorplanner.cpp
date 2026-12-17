/* Better MSHV meteor scatter planner
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvmeteorplanner.h"

#include <algorithm>
#include <utility>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QThread>
#include <QVector>

namespace
{
constexpr int minutesPerDay = 24*60;
constexpr int stepMinutes = 5;

QString showerName(const MeteorScatter::Shower &shower)
{
    return QCoreApplication::translate("HvTxW",shower.name);
}

QString angles(MeteorScatter::Direction direction)
{
    const auto value = QLocale().toString(direction.elevation,'f',1);
    return QStringLiteral("%1° / %2°").arg(qRound(direction.azimuth)%360).arg(value);
}

QString hourMinute(int minute)
{
    if (minute == minutesPerDay) return QStringLiteral("24:00");
    return QTime(0,0).addSecs(60*minute).toString(QStringLiteral("hh:mm"));
}
}

class MeteorForecastJob : public QThread
{
public:
    MeteorForecastJob(const MeteorScatter::Path &path, const QDate &date,
                      const MeteorScatter::Shower *shower, int heightKm, QObject *parent)
        : QThread(parent), path(path), midnight(date,QTime(0,0),Qt::UTC),
          shower(shower), heightKm(heightKm)
    {}

    QVector<MeteorScatter::Forecast> samples;

protected:
    void run() override
    {
        samples.reserve(minutesPerDay/stepMinutes+1);
        for (int minute = 0; minute <= minutesPerDay && !isInterruptionRequested(); minute += stepMinutes)
            samples.append(MeteorScatter::forecast(path,midnight.addSecs(60*minute),shower,heightKm));
    }

private:
    MeteorScatter::Path path;
    QDateTime midnight;
    const MeteorScatter::Shower *shower;
    int heightKm;
};

class MeteorForecastPlot : public QWidget
{
public:
    explicit MeteorForecastPlot(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(98);
        setCursor(Qt::PointingHandCursor);
    }

    void setForecast(const QVector<MeteorScatter::Forecast> &samples, double peak, int start, int end)
    {
        scores.clear();
        scores.reserve(samples.size());
        for (const auto &sample : samples)
            scores.append(peak > 0.0 ? std::min(sample.score()/peak,1.0) : 0.0);
        bestStart = start;
        bestEnd = end;
        update();
    }

    void setMinute(int minute)
    {
        selectedMinute = minute;
        update();
    }

    std::function<void(int)> selectMinute;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QRectF area = chartRect();
        const auto xAt = [&](int minute) {
            return area.left()+area.width()*minute/minutesPerDay;
        };
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(area,palette().base());
        if (bestEnd > bestStart)
        {
            QColor fill = palette().highlight().color();
            fill.setAlpha(42);
            painter.fillRect(QRectF(xAt(bestStart),area.top(),xAt(bestEnd)-xAt(bestStart),area.height()),fill);
        }
        for (int minute = 0; minute <= minutesPerDay; minute += minutesPerDay/4)
        {
            const double x = xAt(minute);
            painter.setPen(palette().mid().color());
            painter.drawLine(QPointF(x,area.top()),QPointF(x,area.bottom()));
            painter.setPen(palette().text().color());
            painter.drawText(QRectF(x-24,area.bottom()+3,48,20),Qt::AlignHCenter,hourMinute(minute));
        }

        if (!scores.isEmpty())
        {
            QPainterPath line;
            line.moveTo(area.left(),area.bottom()-area.height()*scores.first());
            for (int i = 1; i < scores.size(); ++i)
                line.lineTo(xAt(i*stepMinutes),area.bottom()-area.height()*scores.at(i));
            QPainterPath fill = line;
            fill.lineTo(area.bottomRight());
            fill.lineTo(area.bottomLeft());
            fill.closeSubpath();
            QColor color = palette().highlight().color();
            color.setAlpha(34);
            painter.fillPath(fill,color);
            painter.setPen(QPen(palette().highlight().color(),2));
            painter.drawPath(line);
        }
        const double x = xAt(selectedMinute);
        painter.setPen(QPen(palette().text().color(),1,Qt::DashLine));
        painter.drawLine(QPointF(x,area.top()),QPointF(x,area.bottom()));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !selectMinute) return;
        const QRectF area = chartRect();
        const int minute = qRound((event->localPos().x()-area.left())/area.width()*minutesPerDay);
        selectMinute(qBound(0,minute,minutesPerDay-1));
    }

private:
    QRectF chartRect() const { return rect().adjusted(25,6,-25,-25); }

    QVector<double> scores;
    int selectedMinute = 0;
    int bestStart = 0;
    int bestEnd = 0;
};

HvMeteorPlanner::HvMeteorPlanner(const MeteorScatter::Path &path, const QString &localGrid,
                                 const QString &remoteGrid, int heightKm, const QString &showerCode,
                                 std::function<QDateTime()> clock, QWidget *parent)
    : QDialog(parent), path(path), heightKm(heightKm), clock(std::move(clock))
{
    setWindowTitle(tr("Meteor scatter forecast"));
    setObjectName(QStringLiteral("meteorPlanner"));
    setAttribute(Qt::WA_DeleteOnClose);
    setMinimumWidth(530);

    showerBox = new QComboBox(this);
    showerBox->setObjectName(QStringLiteral("forecastShower"));
    showerBox->setAccessibleName(tr("Shower"));
    showerBox->addItem(tr("All showers"));
    for (const auto &shower : MeteorScatter::showers)
        showerBox->addItem(showerName(shower),QString::fromLatin1(shower.code));
    showerBox->setMaxVisibleItems(showerBox->count());
    showerBox->setCurrentIndex(qMax(0,showerBox->findData(showerCode)));

    timeEdit = new QDateTimeEdit(this);
    timeEdit->setObjectName(QStringLiteral("forecastUtc"));
    timeEdit->setAccessibleName(tr("Forecast time in UTC"));
    timeEdit->setTimeSpec(Qt::UTC);
    timeEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm 'UTC'"));
    timeEdit->setCalendarPopup(true);
    timeEdit->setKeyboardTracking(false);
    timeEdit->setDateTime(this->clock().toUTC());
    auto *now = new QPushButton(tr("Now"),this);
    auto *controls = new QHBoxLayout();
    controls->addWidget(showerBox,1);
    controls->addWidget(timeEdit);
    controls->addWidget(now);

    conditions = new QLabel(this);
    conditions->setObjectName(QStringLiteral("forecastConditions"));
    conditions->setWordWrap(true);
    seasonLabel = new QLabel(this);
    seasonLabel->setObjectName(QStringLiteral("forecastSeason"));
    seasonLabel->setWordWrap(true);

    auto *directions = new QGridLayout();
    directions->setHorizontalSpacing(14);
    directions->addWidget(new QLabel(tr("Station"),this),0,0);
    directions->addWidget(new QLabel(tr("Radiant Az / El"),this),0,1);
    directions->addWidget(new QLabel(tr("Antenna Az / El"),this),0,2);
    const QString grids[] = {localGrid,remoteGrid};
    for (int i = 0; i < 2; ++i)
    {
        auto *station = new QLabel(grids[i],this);
        radiant[i] = new QLabel(this);
        antenna[i] = new QLabel(this);
        directions->addWidget(station,i+1,0);
        directions->addWidget(radiant[i],i+1,1);
        directions->addWidget(antenna[i],i+1,2);
    }
    antenna[0]->setObjectName(QStringLiteral("forecastLocalAntenna"));
    antenna[1]->setObjectName(QStringLiteral("forecastRemoteAntenna"));
    directions->setColumnStretch(1,1);
    directions->setColumnStretch(2,1);

    plot = new MeteorForecastPlot(this);
    plot->setObjectName(QStringLiteral("forecastPlot"));
    plot->setAccessibleName(tr("Daily meteor scatter forecast in UTC"));
    plot->setToolTip(tr("The curve compares conditions within this day. Click to inspect a time in UTC."));
    windowLabel = new QLabel(this);
    windowLabel->setObjectName(QStringLiteral("forecastWindow"));
    windowLabel->setWordWrap(true);
    bestTime = new QPushButton(this);
    bestTime->setObjectName(QStringLiteral("forecastBestTime"));
    auto *windowRow = new QHBoxLayout();
    windowRow->addWidget(windowLabel,1);
    windowRow->addWidget(bestTime);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close,this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Reflecting layer at %1 km").arg(heightKm),this));
    layout->addLayout(controls);
    layout->addWidget(conditions);
    layout->addWidget(seasonLabel);
    layout->addLayout(directions);
    layout->addWidget(plot,1);
    layout->addLayout(windowRow);
    layout->addWidget(buttons);

    connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
    connect(now,&QPushButton::clicked,this,[this] { timeEdit->setDateTime(this->clock().toUTC()); });
    connect(bestTime,&QPushButton::clicked,this,[this] { timeEdit->setDateTime(bestMoment); });
    connect(showerBox,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this] {
        updateMoment();
        startForecast();
    });
    connect(timeEdit,&QDateTimeEdit::dateTimeChanged,this,[this] {
        updateMoment();
        if (forecastDate != timeEdit->date()) startForecast();
    });
    plot->selectMinute = [this](int minute) {
        timeEdit->setTime(QTime(0,0).addSecs(60*minute));
    };

    updateMoment();
    startForecast();
}

HvMeteorPlanner::~HvMeteorPlanner()
{
    stopForecast();
}

const MeteorScatter::Shower *HvMeteorPlanner::selectedShower() const
{
    return MeteorScatter::findShower(showerBox->currentData().toString());
}

void HvMeteorPlanner::updateMoment()
{
    const QDateTime utc = timeEdit->dateTime();
    const auto result = MeteorScatter::forecast(path,utc,selectedShower(),heightKm);
    const auto &pointing = result.pointing;
    const QString missing = QString::fromUtf8("—");
    const bool active = pointing.status != MeteorScatter::Status::OutsideSeason;
    radiant[0]->setText(active ? angles(result.localRadiant) : missing);
    radiant[1]->setText(active ? angles(result.remoteRadiant) : missing);
    const bool found = pointing.status == MeteorScatter::Status::Found;
    antenna[0]->setText(found ? angles(pointing.fromLocal) : missing);
    antenna[1]->setText(found ? angles(pointing.fromRemote) : missing);
    plot->setMinute(utc.time().hour()*60+utc.time().minute());

    QString message;
    if (active)
    {
        const QString zhr = result.zhr < 0.1 ? QStringLiteral("<")+QLocale().toString(0.1,'f',1)
                                             : QLocale().toString(result.zhr,'f',1);
        message = tr("%1 · estimated ZHR %2").arg(showerName(*result.shower),zhr);
        if (pointing.status == MeteorScatter::Status::NoSharedHorizon)
            message += tr(" · no shared horizon at this height");
        else if (!found)
            message += tr(" · no compatible reflection");
    }
    else if (result.shower)
        message = tr("%1 · outside the annual season").arg(showerName(*result.shower));
    else
        message = tr("No active showers at this time.");
    conditions->setText(message);
    conditions->setToolTip(tr("ZHR is the modeled visual meteor rate for a radiant at the zenith."));

    const auto *offered = result.shower;
    MeteorScatter::Season dates;
    if (offered)
        dates = MeteorScatter::season(utc,*offered);
    else
    {
        for (const auto &shower : MeteorScatter::showers)
        {
            const auto next = MeteorScatter::season(utc,shower);
            if (!offered || next.start < dates.start)
            {
                offered = &shower;
                dates = next;
            }
        }
    }
    const auto dateFormat = QStringLiteral("dd.MM.yyyy HH:mm");
    const QString seasonName = result.shower ? tr("Season") : tr("Next shower · %1").arg(showerName(*offered));
    seasonLabel->setText(tr("%1  %2 – %3 UTC\nNominal peak %4 UTC")
                         .arg(seasonName,dates.start.toString(dateFormat),
                              dates.end.toString(dateFormat),dates.peak.toString(dateFormat)));
}

void HvMeteorPlanner::startForecast()
{
    stopForecast();
    forecastDate = timeEdit->date();
    bestTime->hide();
    windowLabel->setText(tr("Calculating the day in UTC…"));
    plot->setForecast({},0.0,0,0);
    job = new MeteorForecastJob(path,forecastDate,selectedShower(),heightKm,this);
    connect(job,&QThread::finished,this,&HvMeteorPlanner::finishForecast);
    job->start(QThread::LowestPriority);
}

void HvMeteorPlanner::finishForecast()
{
    if (sender() != job) return;
    job->wait();
    const auto &samples = job->samples;
    const int daySamples = minutesPerDay/stepMinutes;
    const auto best = std::max_element(samples.cbegin(),samples.cbegin()+daySamples,
                                      [](const MeteorScatter::Forecast &a,const MeteorScatter::Forecast &b) {
                                          return a.score() < b.score();
                                      });
    const double peak = best->score();
    if (peak > 0.0)
    {
        const int bestIndex = int(best-samples.cbegin());
        int from = bestIndex;
        int to = bestIndex;
        while (from > 0 && samples.at(from-1).score() >= peak*0.5) --from;
        while (to < daySamples && samples.at(to+1).score() >= peak*0.5) ++to;
        const int start = from*stepMinutes;
        const int end = to*stepMinutes;
        bestMoment = QDateTime(forecastDate,QTime(0,0),Qt::UTC).addSecs(bestIndex*stepMinutes*60);
        const QString range = start == end ? hourMinute(start) : hourMinute(start)+QStringLiteral("–")+hourMinute(end);
        windowLabel->setText(tr("Suggested window %1 UTC · %2").arg(range,showerName(*best->shower)));
        windowLabel->setToolTip(tr("The samples around the daily maximum with at least half its modeled score."));
        bestTime->setText(tr("Go to %1").arg(bestMoment.toString(QStringLiteral("HH:mm"))));
        bestTime->show();
        plot->setForecast(samples,peak,start,end);
    }
    else
    {
        windowLabel->setText(tr("No compatible shower reflection on this date."));
        windowLabel->setToolTip(QString());
        plot->setForecast(samples,0.0,0,0);
    }
    stopForecast();
}

void HvMeteorPlanner::stopForecast()
{
    if (!job) return;
    auto *oldJob = job;
    job = nullptr;
    disconnect(oldJob,nullptr,this,nullptr);
    oldJob->requestInterruption();
    oldJob->wait();
    oldJob->deleteLater();
}
