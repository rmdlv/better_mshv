/* MSHV meteor scatter pointing
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvmeteorscatter.h"

#include <algorithm>
#include <cmath>
#include <QCoreApplication>

namespace MeteorScatter
{
// IMO working list (peak and radiant) and Stellarium's generic shower catalog
// (season limits, radiant drift and activity slopes). Positions use J2000.
// https://www.imo.net/files/data/calendar/cal2027.pdf#page=25
// https://github.com/Stellarium/stellarium/blob/master/plugins/MeteorShowers/resources/MeteorShowers.json
const Shower showers[showerCount] = {
    {"GEM", QT_TRANSLATE_NOOP("HvTxW", "Geminids"),                 251, 262.20, 268, 112,  33, 1.15, -0.16, 35, 150, 0.39, 0.72},
    {"QUA", QT_TRANSLATE_NOOP("HvTxW", "Quadrantids"),              275, 283.15, 292, 230,  49, 0.56, -0.25, 41, 100, 1.80, 1.80},
    {"LYR", QT_TRANSLATE_NOOP("HvTxW", "Lyrids"),                    23,  32.32,  40, 271,  34, 0.66,  0.02, 49,  18, 0.22, 0.22},
    {"ETA", QT_TRANSLATE_NOOP("HvTxW", "Eta Aquariids"),             28,  45.50,  66, 338,  -1, 0.92,  0.37, 66,  50, 0.08, 0.08},
    {"SDA", QT_TRANSLATE_NOOP("HvTxW", "Southern Delta Aquariids"), 109, 128.00, 150, 340, -16, 0.75,  0.21, 41,  25, 0.091,0.091},
    {"PER", QT_TRANSLATE_NOOP("HvTxW", "Perseids"),                 114, 140.00, 151,  48,  58, 1.40,  0.26, 59, 100, 0.20, 0.20},
    {"ORI", QT_TRANSLATE_NOOP("HvTxW", "Orionids"),                 188, 208.00, 225,  95,  16, 1.03, -0.05, 66,  20, 0.12, 0.12},
    {"LEO", QT_TRANSLATE_NOOP("HvTxW", "Leonids"),                  223, 235.27, 248, 152,  22, 0.99, -0.36, 71,  15, 0.39, 0.39},
    {"URS", QT_TRANSLATE_NOOP("HvTxW", "Ursids"),                   264, 270.70, 274, 217,  76, 0.05, -0.31, 33,  10, 0.61, 0.61},
    {"ARI", QT_TRANSLATE_NOOP("HvTxW", "Daytime Arietids"),           52,  76.70,  93,  44,  24, 1.05,  0.28, 38,  30, 0.10, 0.10}
};

const Shower *findShower(const QString &code)
{
    for (const auto &shower : showers)
        if (code == QLatin1String(shower.code)) return &shower;
    return nullptr;
}

namespace
{
constexpr double radians = 3.14159265358979323846/180.0;
constexpr double earthRadius = 6378.2064;
constexpr double earthGravity = 398600.4418; // km^3/s^2
constexpr double earthRotation = 7.292115e-5; // rad/s
constexpr double millisecondsPerDay = 86400000.0;
constexpr double j2000FromUnix = 10957.5;

double daysAt(const QDateTime &time)
{
    return time.toMSecsSinceEpoch()/millisecondsPerDay-j2000FromUnix;
}

double wrapDegrees(double angle)
{
    const double wrapped = std::fmod(angle,360.0);
    return wrapped < 0.0 ? wrapped+360.0 : wrapped;
}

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
    return {std::cos(latitude)*std::cos(longitude),std::cos(latitude)*std::sin(longitude),std::sin(latitude)};
}

double solarLongitude(double days)
{
    const double t = days/36525.0;
    const double mean = 280.46646+(36000.76983+0.0003032*t)*t;
    const double anomaly = std::remainder(357.52911+(35999.05029-0.0001537*t)*t,360.0)*radians;
    const double equation = (1.914602-(0.004817+0.000014*t)*t)*std::sin(anomaly)
                            +(0.019993-0.000101*t)*std::sin(2.0*anomaly)+0.000289*std::sin(3.0*anomaly);
    // Keep this unwrapped for the inverse calculation. The catalog uses the J2000 ecliptic.
    return mean+equation-(1.397+0.00031*t)*t;
}

QDateTime timeAtLongitude(double target, double nearbyDays)
{
    double before = nearbyDays-370.0;
    double after = nearbyDays+370.0;
    for (int i = 0; i < 36; ++i)
    {
        const double middle = (before+after)*0.5;
        if (solarLongitude(middle) < target) before = middle;
        else after = middle;
    }
    const double unixDays = (before+after)*0.5+j2000FromUnix;
    return QDateTime::fromMSecsSinceEpoch(qRound64(unixDays*millisecondsPerDay),Qt::UTC);
}

Vector radiantDirection(double days, double fromPeak, const Shower &shower)
{
    const double t = days/36525.0;
    double ra = (shower.rightAscension+fromPeak*shower.rightAscensionDrift)*radians;
    double dec = (shower.declination+fromPeak*shower.declinationDrift)*radians;

    // Precess J2000 equatorial coordinates to the mean equator of date.
    const double zeta = (2306.2181+(0.30188+0.017998*t)*t)*t*radians/3600.0;
    const double z = (2306.2181+(1.09468+0.018203*t)*t)*t*radians/3600.0;
    const double theta = (2004.3109-(0.42665+0.041833*t)*t)*t*radians/3600.0;
    const double a = std::cos(dec)*std::sin(ra+zeta);
    const double b = std::cos(theta)*std::cos(dec)*std::cos(ra+zeta)-std::sin(theta)*std::sin(dec);
    const double c = std::sin(theta)*std::cos(dec)*std::cos(ra+zeta)+std::cos(theta)*std::sin(dec);
    ra = std::atan2(a,b)+z;
    dec = std::atan2(c,std::hypot(a,b));

    const double sidereal = 280.46061837+360.98564736629*days+(0.000387933-t/38710000.0)*t*t;
    return position(dec,ra-std::remainder(sidereal,360.0)*radians);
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
        const Vector rotation = Vector{-up.y,up.x,0.0}*rotationOverSpeed;
        if (horizontalLength < 1e-12) return radiant+rotation;

        // Invert z_geocentric = z_apparent + 2 atan(k * tan(z_apparent/2)).
        // The positive quadratic root keeps a radiant near the nadir below the horizon.
        const double s = std::sqrt(std::max(0.0,(1.0-vertical)*0.5));
        const double c = (1.0+zenithAttraction)*std::sqrt(std::max(0.0,(1.0+vertical)*0.5));
        const double tangent = 2.0*s/(c+std::sqrt(c*c+4.0*zenithAttraction*s*s));
        const double tangentSquared = tangent*tangent;
        const double normalization = 1.0+tangentSquared;
        return up*((1.0-tangentSquared)/normalization)
               +horizontal*(2.0*tangent/(normalization*horizontalLength))+rotation;
    }

    double residual(Vector up) const
    {
        const Vector outward1 = (up-station*horizon).unit();
        const Vector outward2 = (up-otherStation*horizon).unit();
        // A specular trail is perpendicular to the sum of the two look directions.
        return (outward1+outward2).dot(directionAt(up));
    }
};

Direction anglesFrom(Vector look, Vector station, double longitude)
{
    const Vector east = {-std::sin(longitude),std::cos(longitude),0.0};
    const Vector north = {-station.z*std::cos(longitude),-station.z*std::sin(longitude),
                          std::hypot(station.x,station.y)};
    const double n = north.dot(look);
    const double e = east.dot(look);
    const double azimuth = wrapDegrees(std::atan2(e,n)/radians);
    const double elevation = std::atan2(station.dot(look),std::hypot(n,e))/radians;
    return {azimuth,elevation};
}

Pointing calculate(const Path &path, Vector station, Vector other, Vector radiant,
                   double entrySpeed, int heightKm)
{
    const double trailRadius = earthRadius+heightKm;
    const double horizon = earthRadius/trailRadius;
    if (station.dot(other) <= 2.0*horizon*horizon-1.0)
        return {Status::NoSharedHorizon,{},{},0.0};

    const Vector middle = (station+other).unit();
    const double stationAlongMiddle = middle.dot(station);
    const double geocentricSpeed = std::sqrt(entrySpeed*entrySpeed-2.0*earthGravity/trailRadius);
    const Reflection reflection = {station,other,radiant,horizon,
                                   (entrySpeed-geocentricSpeed)/(entrySpeed+geocentricSpeed),
                                   earthRotation*trailRadius/entrySpeed};
    const auto bothAngles = [&](Vector point) -> Pointing {
        const Vector localLook = point-station*horizon;
        const Vector remoteLook = point-other*horizon;
        const double r1 = std::sqrt(localLook.dot(localLook));
        const double r2 = std::sqrt(remoteLook.dot(remoteLook));
        const double rMid = std::sqrt(1.0+horizon*horizon-2.0*horizon*stationAlongMiddle);
        // Projected influx times the underdense echo range term, relative to the midpoint.
        const double projection = std::max(0.0,reflection.directionAt(point).unit().dot(point));
        const double rangeWeight = 2.0*rMid*rMid*rMid/(r1*r2*(r1+r2));
        return {Status::Found,anglesFrom(localLook,station,path.local.longitude*radians),
                              anglesFrom(remoteLook,other,path.remote.longitude*radians),
                              projection*rangeWeight};
    };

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
    if (!found) return {Status::NoReflection,{},{},0.0};
    const double coarseHeading = bestHeading;
    for (int i = -10; i <= 10; ++i)
        search(coarseHeading+i*0.2*radians);

    return bothAngles(bestPoint);
}

Forecast evaluate(const Path &path, double days, double longitude, const Shower &shower, int heightKm)
{
    Forecast result;
    result.shower = &shower;
    const double fromStart = wrapDegrees(longitude-shower.startSolarLongitude);
    const double length = wrapDegrees(shower.endSolarLongitude-shower.startSolarLongitude);
    if (fromStart > length) return result;

    const double fromPeak = fromStart-wrapDegrees(shower.peakSolarLongitude-shower.startSolarLongitude);
    const double slope = fromPeak < 0.0 ? shower.riseSlope : shower.fallSlope;
    result.zhr = shower.peakZhr*std::pow(10.0,-slope*std::abs(fromPeak));
    const Vector radiant = radiantDirection(days,fromPeak,shower);
    const Vector local = position(path.local.latitude*radians,path.local.longitude*radians);
    const Vector remote = position(path.remote.latitude*radians,path.remote.longitude*radians);
    result.localRadiant = anglesFrom(radiant,local,path.local.longitude*radians);
    result.remoteRadiant = anglesFrom(radiant,remote,path.remote.longitude*radians);
    result.pointing = calculate(path,local,remote,radiant,shower.entrySpeed,heightKm);
    return result;
}
}

Forecast forecast(const Path &path, const QDateTime &time, const Shower *shower, int heightKm)
{
    if (!time.isValid()) return {};
    const double days = daysAt(time);
    const double longitude = solarLongitude(days);
    if (shower) return evaluate(path,days,longitude,*shower,heightKm);

    Forecast best;
    for (const auto &candidate : showers)
    {
        const Forecast current = evaluate(path,days,longitude,candidate,heightKm);
        if (current.score() > best.score() ||
            (current.score() == best.score() && current.zhr > best.zhr))
            best = current;
    }
    return best;
}

Season season(const QDateTime &time, const Shower &shower)
{
    if (!time.isValid()) return {};
    const double days = daysAt(time);
    const double longitude = solarLongitude(days);
    const double fromStart = wrapDegrees(longitude-shower.startSolarLongitude);
    const double length = wrapDegrees(shower.endSolarLongitude-shower.startSolarLongitude);
    const double start = longitude-fromStart+(fromStart > length ? 360.0 : 0.0);
    const double peak = start+wrapDegrees(shower.peakSolarLongitude-shower.startSolarLongitude);
    return {timeAtLongitude(start,days),timeAtLongitude(peak,days),timeAtLongitude(start+length,days)};
}
}
