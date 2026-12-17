/* Better MSHV meteor scatter planner
 * May be used under the terms of the GNU General Public License (GPL)
 */
#ifndef HVMETEORPLANNER_H
#define HVMETEORPLANNER_H

#include "hvmeteorscatter.h"
#include <QDialog>
#include <functional>

class QComboBox;
class QDateTimeEdit;
class QLabel;
class QPushButton;
class MeteorForecastJob;
class MeteorForecastPlot;

class HvMeteorPlanner : public QDialog
{
    Q_OBJECT

public:
    HvMeteorPlanner(const MeteorScatter::Path &path, const QString &localGrid,
                    const QString &remoteGrid, int heightKm, const QString &showerCode,
                    std::function<QDateTime()> clock, QWidget *parent);
    ~HvMeteorPlanner() override;

private:
    const MeteorScatter::Shower *selectedShower() const;
    void updateMoment();
    void startForecast();
    void finishForecast();
    void stopForecast();

    MeteorScatter::Path path;
    int heightKm;
    std::function<QDateTime()> clock;
    QComboBox *showerBox;
    QDateTimeEdit *timeEdit;
    QLabel *conditions;
    QLabel *seasonLabel;
    QLabel *radiant[2];
    QLabel *antenna[2];
    QLabel *windowLabel;
    QPushButton *bestTime;
    MeteorForecastPlot *plot;
    MeteorForecastJob *job = nullptr;
    QDate forecastDate;
    QDateTime bestMoment;
};

#endif
