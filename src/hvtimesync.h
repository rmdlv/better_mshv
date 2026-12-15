/* Better MSHV automatic UTC synchronization
 * May be used under the terms of the GNU General Public License (GPL)
 */
#ifndef HVTIMESYNC_H
#define HVTIMESYNC_H

#include <QDialog>
#include <QElapsedTimer>
#include <QHostInfo>
#include <QSettings>
#include <QTimer>
#include <QUdpSocket>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QSpinBox;

class HvTimeSync : public QDialog
{
    Q_OBJECT
public:
    HvTimeSync(const QString &settingsPath,QWidget *parent);
    ~HvTimeSync() override;
    void LoadSettings(const QString &settings);
    QString SaveSettings() const;
    qint64 RestoreCorrection();
    void Start();
    qint64 ApplyCorrection(qint64 milliseconds);

signals:
    void OffsetMeasured(qint64 milliseconds);

private slots:
    void hostResolved(const QHostInfo &result);

private:
    void apply();
    void reject() override;
    void showSettings();
    void stopAttempt();
    void startCycle();
    void tryNextServer();
    void sendRequest(const QHostAddress &address);
    void readReplies();
    void scheduleNext();
    void rememberCorrection(qint64 milliseconds);

    QSettings state;
    QTimer cycle;
    QTimer timeout;
    QUdpSocket socket;
    QElapsedTimer flight;
    QStringList servers;
    QString currentServer;
    QHostAddress requestedAddress;
    quint16 requestedPort = 123;
    qint64 sentUtcMs = 0;
    quint64 transmitStamp = 0;
    int lookupId = -1;
    int nextServer = 0;
    int intervalMinutes = 30;
    bool syncEnabled = true;
    bool updateWindowsClock = false;

    QCheckBox *enabled;
    QCheckBox *systemClock;
    QSpinBox *interval;
    QPlainTextEdit *serverEditor;
    QLabel *status;
    QLabel *lastResult;
    QLabel *clockStatus;
};

#endif
