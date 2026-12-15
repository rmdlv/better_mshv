/* MSHV meteor scatter pointing
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvmeteorscatter.h"

#include <cmath>
#include <QCoreApplication>

namespace MeteorScatter
{
// IMO 2026 calendar, tables 5 and 6. Dates are recurring activity windows.
// The radiant drift is approximated in degrees per degree of solar longitude.
// https://www.imo.net/files/meteor-shower/cal2026.pdf#page=25
const Shower showers[showerCount] = {
    {"GEM", QT_TRANSLATE_NOOP("HvTxW", "Geminids"),              1204, 1220, 262.20, 112.0,  33.0, 1.00, -0.07, 35.0},
    {"QUA", QT_TRANSLATE_NOOP("HvTxW", "Quadrantids"),           1228,  112, 283.15, 230.0,  49.0, 0.60, -0.20, 41.0},
    {"LYR", QT_TRANSLATE_NOOP("HvTxW", "Lyrids"),                 414,  430,  32.32, 271.0,  34.0, 1.10,  0.00, 49.0},
    {"ETA", QT_TRANSLATE_NOOP("HvTxW", "Eta Aquariids"),          419,  528,  45.50, 338.0,  -1.0, 0.90,  0.40, 66.0},
    {"SDA", QT_TRANSLATE_NOOP("HvTxW", "Southern Delta Aquariids"),712,  823, 128.00, 340.0, -16.0, 0.75,  0.25, 41.0},
    {"PER", QT_TRANSLATE_NOOP("HvTxW", "Perseids"),               717,  824, 140.00,  48.0,  58.0, 1.45,  0.25, 59.0},
    {"ORI", QT_TRANSLATE_NOOP("HvTxW", "Orionids"),              1002, 1107, 208.00,  95.0,  16.0, 0.65,  0.10, 66.0},
    {"LEO", QT_TRANSLATE_NOOP("HvTxW", "Leonids"),               1106, 1130, 235.27, 152.0,  22.0, 0.60, -0.25, 71.0},
    {"URS", QT_TRANSLATE_NOOP("HvTxW", "Ursids"),                1217, 1226, 270.70, 217.0,  76.0, 0.00, -0.30, 33.0}
};

namespace
{
constexpr double radians = 3.14159265358979323846/180.0;
constexpr double earthRadius = 6378.2064;
constexpr double earthGravity = 398600.4418; // km^3/s^2
constexpr double earthRotation = 7.292115e-5; // rad/s

struct Vector
{
    double x, y, z;

    Vector operator+(Vector b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vector operator-(Vector b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vector operator*(double k) const { return {x*k, y*k, z*k}; }
    double dot(Vector b) const { return x*b.x+y*b.y+z*b.z; }
    Vector unit() const { return *this*(1.0/std::sqrt(dot(*this))); }
};

Vector position(double latitude, double longitude)
{
    return {std::cos(latitude)*std::cos(longitude), std::cos(latitude)*std::sin(longitude), std::sin(latitude)};
}

double solarLongitude(double centuries)
{
    const double t = centuries;
    const double mean = 280.46646+(36000.76983+0.0003032*t)*t;
    const double anomaly = std::remainder(357.52911+(35999.05029-0.0001537*t)*t,360.0)*radians;
    const double equation = (1.914602-(0.004817+0.000014*t)*t)*std::sin(anomaly)
                            +(0.019993-0.000101*t)*std::sin(2.0*anomaly)+0.000289*std::sin(3.0*anomaly);
    // The catalog uses the J2000 ecliptic.
    return mean+equation-(1.397+0.00031*t)*t;
}

Vector radiantDirection(double days, const Shower &shower)
{
    const double t = days/36525.0;
    const double drift = std::remainder(solarLongitude(t)-shower.peakSolarLongitude,360.0);
    double ra = (shower.rightAscension+drift*shower.rightAscensionDrift)*radians;
    double dec = (shower.declination+drift*shower.declinationDrift)*radians;

    // Precess J2000 equatorial coordinates to the mean equator of date.
    const double zeta = (2306.2181+(0.30188+0.017998*t)*t)*t*radians/3600.0;
    const double z = (2306.2181+(1.09468+0.018203*t)*t)*t*radians/3600.0;
    const double theta = (2004.3109-(0.42665+0.041833*t)*t)*t*radians/3600.0;
    const double a = std::cos(dec)*std::sin(ra+zeta);
    const double b = std::cos(theta)*std::cos(dec)*std::cos(ra+zeta)-std::sin(theta)*std::sin(dec);
    const double c = std::sin(theta)*std::cos(dec)*std::cos(ra+zeta)+std::cos(theta)*std::sin(dec);
    ra = std::atan2(a,b)+z;
    dec = std::atan2(c,std::hypot(a,b));

    // Rotate from the celestial frame to Earth-fixed coordinates.
    const double sidereal = 280.46061837+360.98564736629*days+(0.000387933-t/38710000.0)*t*t;
    return position(dec, ra-std::remainder(sidereal,360.0)*radians);
}

struct Reflection
{
    Vector station, otherStation, radiant;
    double horizon;
    double zenithAttraction;
    double rotationOverSpeed;

    Vector directionAt(Vector up) const
    {
        const double vertical = radiant.dot(up);
        const Vector horizontal = radiant-up*vertical;
        const double horizontalLength = std::sqrt(horizontal.dot(horizontal));
        if (horizontalLength < 1e-12) return radiant;
        const double zenith = std::atan2(horizontalLength,vertical);
        const double apparent = zenith-2.0*std::atan(zenithAttraction*std::tan(zenith/2.0));
        const Vector rotation = {-up.y,up.x,0.0};
        return up*std::cos(apparent)+horizontal*(std::sin(apparent)/horizontalLength)+rotation*rotationOverSpeed;
    }

    double residual(Vector up) const
    {
        const Vector outward1 = (up-station*horizon).unit();
        const Vector outward2 = (up-otherStation*horizon).unit();
        // A specular trail is perpendicular to the sum of the two look directions.
        return (outward1+outward2).dot(directionAt(up));
    }
};

Direction anglesAt(Vector point, Vector station, double longitude, double horizon)
{
    const Vector look = point-station*horizon;
    const Vector east = {-std::sin(longitude),std::cos(longitude),0.0};
    const Vector north = {-station.z*std::cos(longitude),-station.z*std::sin(longitude),
                          std::hypot(station.x,station.y)};
    const double n = north.dot(look);
    const double e = east.dot(look);
    const double azimuth = std::fmod(std::atan2(e,n)/radians+360.0,360.0);
    const double elevation = std::atan2(station.dot(look),std::hypot(n,e))/radians;
    return {azimuth,elevation};
}
}

Pointing calculate(double latitude, double longitude, double otherLatitude, double otherLongitude,
                   const QDateTime &time, const Shower &shower, int heightKm)
{
    const QDateTime utc = time.toUTC();
    const int monthDay = utc.date().month()*100+utc.date().day();
    const bool afterStart = monthDay >= shower.startMonthDay;
    const bool beforeEnd = monthDay <= shower.endMonthDay;
    const bool active = shower.startMonthDay <= shower.endMonthDay ? afterStart && beforeEnd : afterStart || beforeEnd;
    if (!active) return {Status::OutsideSeason,{},{}};

    const double trailRadius = earthRadius+heightKm;
    const double horizon = earthRadius/trailRadius;
    const Vector station = position(latitude*radians,longitude*radians);
    const Vector other = position(otherLatitude*radians,otherLongitude*radians);
    if (station.dot(other) <= 2.0*horizon*horizon-1.0)
        return {Status::NoSharedHorizon,{},{}};
    const auto bothAngles = [&](Vector point) -> Pointing {
        return {Status::Found,anglesAt(point,station,longitude*radians,horizon),
                              anglesAt(point,other,otherLongitude*radians,horizon)};
    };
    const Vector middle = (station+other).unit();
    const double stationAlongMiddle = middle.dot(station);
    const double days = utc.toMSecsSinceEpoch()/86400000.0-10957.5;
    const double speed = shower.entrySpeed;
    const double geocentricSpeed = std::sqrt(speed*speed-2.0*earthGravity/trailRadius);
    const Reflection reflection = {station,other,radiantDirection(days,shower),horizon,
                                   (speed-geocentricSpeed)/(speed+geocentricSpeed),
                                   earthRotation*trailRadius/speed};
    const double atMiddle = reflection.residual(middle);
    if (std::abs(atMiddle) < 1e-10 && reflection.directionAt(middle).dot(middle) > 0.0)
        return bothAngles(middle);

    const double lon = std::atan2(middle.y,middle.x);
    const double lat = std::atan2(middle.z,std::hypot(middle.x,middle.y));
    const Vector north = position(lat+90.0*radians,lon);
    const Vector east = {-std::sin(lon),std::cos(lon),0.0};
    Vector bestPoint = middle;
    double bestDistance = 1.0;
    double bestHeading = 0.0;
    bool found = false;
    const auto search = [&](double heading)
    {
        const Vector direction = north*std::cos(heading)+east*std::sin(heading);
        const auto point = [=](double distance) {
            return middle*std::cos(distance)+direction*std::sin(distance);
        };
        // Along this heading, stop at the nearer of the two stations' horizon limits.
        const double lateral = std::abs(direction.dot(station));
        const double limit = std::acos(horizon/std::hypot(stationAlongMiddle,lateral))
                             -std::atan2(lateral,stationAlongMiddle);
        if (limit <= 1e-10) return;
        constexpr int subdivisions = 24;
        double previous = atMiddle;
        for (int i = 1; i <= subdivisions; ++i)
        {
            const double upper = (limit-1e-10)*i/subdivisions;
            const double lower = (limit-1e-10)*(i-1)/subdivisions;
            if (lower >= bestDistance) return;
            const double current = reflection.residual(point(upper));
            if ((current <= 0.0 && previous > 0.0) || (current >= 0.0 && previous < 0.0))
            {
                double lo = lower;
                double hi = upper;
                for (int k = 0; k < 24; ++k)
                {
                    const double test = (lo+hi)*0.5;
                    if ((reflection.residual(point(test)) > 0.0) == (previous > 0.0)) lo = test;
                    else hi = test;
                }
                const double distance = (lo+hi)*0.5;
                const Vector candidate = point(distance);
                if (reflection.directionAt(candidate).dot(candidate) > 0.0 && distance < bestDistance)
                {
                    bestDistance = distance;
                    bestHeading = heading;
                    bestPoint = candidate;
                    found = true;
                    return;
                }
            }
            previous = current;
        }
    };

    for (int heading = 0; heading < 360; heading += 2)
        search(heading*radians);
    if (!found) return {Status::NoReflection,{},{}};
    const double coarseHeading = bestHeading;
    for (int i = -10; i <= 10; ++i)
        search(coarseHeading+i*0.2*radians);

    return bothAngles(bestPoint);
}
}
