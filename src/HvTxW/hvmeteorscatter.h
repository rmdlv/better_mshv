/* MSHV meteor scatter pointing
 * May be used under the terms of the GNU General Public License (GPL)
 */
#ifndef HVMETEORSCATTER_H
#define HVMETEORSCATTER_H

#include <QDateTime>

namespace MeteorScatter
{
struct Shower
{
    const char *code;
    const char *name;
    double startSolarLongitude;
    double peakSolarLongitude;
    double endSolarLongitude;
    double rightAscension;
    double declination;
    double rightAscensionDrift;
    double declinationDrift;
    double entrySpeed;
    double peakZhr;
    double riseSlope;
    double fallSlope;
};

constexpr int showerCount = 10;
extern const Shower showers[showerCount];
const Shower *findShower(const QString &code);

enum class Status { Found, OutsideSeason, NoSharedHorizon, NoReflection };

constexpr int defaultHeightKm = 100;
constexpr int minHeightKm = 60;
constexpr int maxHeightKm = 150;

struct Direction
{
    double azimuth;
    double elevation;
};

struct Station
{
    double latitude;
    double longitude;
};

struct Path
{
    Station local;
    Station remote;
};

struct Pointing
{
    Status status;
    Direction fromLocal;
    Direction fromRemote;
    double geometryWeight;
};

struct Season
{
    QDateTime start;
    QDateTime peak;
    QDateTime end;
};

struct Forecast
{
    const Shower *shower = nullptr;
    Pointing pointing = {Status::OutsideSeason,{},{},0.0};
    Direction localRadiant = {};
    Direction remoteRadiant = {};
    double zhr = 0.0;

    double score() const { return zhr*pointing.geometryWeight; }
};

// Coordinates in degrees, with east longitude positive. A null shower
// selects the strongest usable stream among the catalog entries.
Forecast forecast(const Path &path, const QDateTime &time, const Shower *shower, int heightKm);

// The current season when active and the next season otherwise.
Season season(const QDateTime &time, const Shower &shower);
}

#endif
