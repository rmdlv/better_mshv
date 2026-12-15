/* Better MSHV decode filters
 * May be used under the terms of the GNU General Public License (GPL)
 */
#ifndef DECODEFILTERS_H
#define DECODEFILTERS_H

#include <QStringList>

struct DecodeFilters
{
    enum Criterion { Message, Callsign, CallFragment, Prefix, Locator, Country, Continent, Count };

    struct Lists
    {
        QStringList allow;
        QStringList block;
    };

    Lists rules[Count];
    bool enabled = false;
    bool allowWorked = false;
    bool blockWorked = false;
    bool filterUdp = false;
    bool filterAutoReplies = false;
    bool protectRx = false;

    bool active() const
    {
        if (!enabled) return false;
        if (allowWorked || blockWorked) return true;
        for (const auto &rule : rules)
            if (!rule.allow.isEmpty() || !rule.block.isEmpty()) return true;
        return false;
    }

    bool usesWorkedBefore() const { return enabled && (allowWorked || blockWorked); }
};

#endif
