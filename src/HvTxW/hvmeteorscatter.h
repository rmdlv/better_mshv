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
    int startMonthDay;
    int endMonthDay;
    double peakSolarLongitude;
    double rightAscension;
    double declination;
    double rightAscensionDrift;
    double declinationDrift;
    double entrySpeed;
};

constexpr int showerCount = 9;
extern const Shower showers[showerCount];

enum class Status { Found, OutsideSeason, NoSharedHorizon, NoReflection };

constexpr int defaultHeightKm = 100;
constexpr int minHeightKm = 60;
constexpr int maxHeightKm = 150;

struct Direction
{
    double azimuth;
    double elevation;
};

struct Pointing
{
    Status status;
    Direction fromLocal;
    Direction fromRemote;
};

// Coordinates in degrees, with east longitude positive.
Pointing calculate(double latitude, double longitude, double otherLatitude, double otherLongitude,
                   const QDateTime &time, const Shower &shower, int heightKm);
}

#endif
