/* MSHV FilterDialog
 * Copyright 2020 Hrisimir Hristov, LZ2HV
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvfilterdialog.h"

#include <QCheckBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{
QStringList parseList(const QString &text)
{
    QStringList values;
    for (const auto &item : text.split(','))
    {
        const QString value = item.simplified();
        if (!value.isEmpty() && !values.contains(value,Qt::CaseInsensitive))
            values.append(value);
    }
    return values;
}

QStringList legacyList(const QString &text)
{
    if (!text.startsWith("1,")) return {};
    return parseList(text.mid(2));
}

QStringList legacyMessages(const QString &text)
{
    QStringList values;
    for (const auto &pattern : legacyList(text))
    {
        const bool suffix = pattern == "RRR" || pattern == "RR73" || pattern == "73";
        values.append(suffix ? pattern+"$" : "^"+pattern);
    }
    return values;
}
}

HvFilterDialog::HvFilterDialog(bool dark,QWidget *parent) : QDialog(parent)
{
    Q_UNUSED(dark);
    setWindowTitle(tr("Decode List Filters"));
    setObjectName("decodeFiltersDialog");

    auto *outer = new QVBoxLayout(this);
    enabled = new QCheckBox(tr("Enable decode filters"),this);
    outer->addWidget(enabled);

    auto *grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Allow list"),this),0,1);
    grid->addWidget(new QLabel(tr("Block list"),this),0,2);
    grid->setColumnStretch(1,1);
    grid->setColumnStretch(2,1);

    const QString fields[] = {tr("Message text"),tr("Callsign"),tr("DX call contains"),tr("DX prefix"),
                              tr("Grid locator"),tr("Country"),tr("Continent")};
    const QString examples[] = {"^CQ, RR73$","K1ABC, UA9JDH","/P, /QRP","K, UA9",
                                 "FN20, MP80",tr("Country name"),"AF, AN, AS, EU, NA, OC, SA"};
    for (int i = 0; i < DecodeFilters::Count; ++i)
    {
        grid->addWidget(new QLabel(fields[i],this),i+1,0);
        allowFields[i] = new QLineEdit(this);
        blockFields[i] = new QLineEdit(this);
        allowFields[i]->setObjectName("allowFilter"+QString::number(i));
        blockFields[i]->setObjectName("blockFilter"+QString::number(i));
        allowFields[i]->setAccessibleName(tr("Allow %1").arg(fields[i]));
        blockFields[i]->setAccessibleName(tr("Block %1").arg(fields[i]));
        for (auto *edit : {allowFields[i],blockFields[i]})
        {
            edit->setPlaceholderText(examples[i]);
            edit->setClearButtonEnabled(true);
        }
        grid->addWidget(allowFields[i],i+1,1);
        grid->addWidget(blockFields[i],i+1,2);
    }

    allowWorked = new QCheckBox(tr("Only"),this);
    blockWorked = new QCheckBox(tr("Hide"),this);
    grid->addWidget(new QLabel(tr("Worked before"),this),DecodeFilters::Count+1,0);
    grid->addWidget(allowWorked,DecodeFilters::Count+1,1);
    grid->addWidget(blockWorked,DecodeFilters::Count+1,2);
    outer->addLayout(grid);

    auto *hint = new QLabel(tr("Separate entries with commas. Use ^ for the start and $ for the end of a message. "
                               "A block match takes priority over an allow match."),this);
    hint->setWordWrap(true);
    outer->addWidget(hint);
    filterUdp = new QCheckBox(tr("Apply Filters to UDP Decoded Text Messages Broadcast"),this);
    filterAutoReplies = new QCheckBox(tr("Use Filters For Automatic Sequencing Answer (Not Recommended)"),this);
    protectRx = new QCheckBox(tr("Keep replies to me and decodes near RX visible"),this);
    protectRx->setToolTip(tr("The block lists still apply to these messages."));
    showShortcut = new QCheckBox(tr("Show the filter button in the main window"),this);
    outer->addWidget(filterUdp);
    outer->addWidget(filterAutoReplies);
    outer->addWidget(protectRx);
    outer->addWidget(showShortcut);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|
                                         QDialogButtonBox::Apply|QDialogButtonBox::RestoreDefaults,this);
    outer->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,this,[this] { apply(); accept(); });
    connect(buttons,&QDialogButtonBox::rejected,this,&HvFilterDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,this,&HvFilterDialog::apply);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QPushButton::clicked,this,[this] {
        for (int i = 0; i < DecodeFilters::Count; ++i)
        {
            allowFields[i]->clear();
            blockFields[i]->clear();
        }
        for (auto *box : {enabled,allowWorked,blockWorked,filterUdp,filterAutoReplies,protectRx}) box->setChecked(false);
        showShortcut->setChecked(true);
    });

    pb_fltrOnOff = new QPushButton();
    connect(pb_fltrOnOff,&QPushButton::clicked,this,[this] {
        if (!filters.enabled)
        {
            bool hasRules = filters.allowWorked || filters.blockWorked;
            for (const auto &rule : filters.rules)
                hasRules = hasRules || !rule.allow.isEmpty() || !rule.block.isEmpty();
            if (!hasRules)
            {
                exec();
                return;
            }
        }
        filters.enabled = !filters.enabled;
        showSettings();
        publish();
    });
    showSettings();
    publish();
}

void HvFilterDialog::SetFont(QFont value)
{
    setFont(value);
    pb_fltrOnOff->setFont(value);
}

void HvFilterDialog::SetCountries(const QStringList &countries)
{
    for (auto *edit : {allowFields[DecodeFilters::Country],blockFields[DecodeFilters::Country]})
    {
        auto *completer = new QCompleter(countries,edit);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
        edit->setCompleter(completer);
    }
}

void HvFilterDialog::showSettings()
{
    enabled->setChecked(filters.enabled);
    allowWorked->setChecked(filters.allowWorked);
    blockWorked->setChecked(filters.blockWorked);
    filterUdp->setChecked(filters.filterUdp);
    filterAutoReplies->setChecked(filters.filterAutoReplies);
    protectRx->setChecked(filters.protectRx);
    showShortcut->setChecked(shortcutVisible);
    for (int i = 0; i < DecodeFilters::Count; ++i)
    {
        allowFields[i]->setText(filters.rules[i].allow.join(", "));
        blockFields[i]->setText(filters.rules[i].block.join(", "));
    }
}

void HvFilterDialog::apply()
{
    filters.enabled = enabled->isChecked();
    filters.allowWorked = allowWorked->isChecked();
    filters.blockWorked = blockWorked->isChecked();
    filters.filterUdp = filterUdp->isChecked();
    filters.filterAutoReplies = filterAutoReplies->isChecked();
    filters.protectRx = protectRx->isChecked();
    shortcutVisible = showShortcut->isChecked();
    for (int i = 0; i < DecodeFilters::Count; ++i)
        filters.rules[i] = {parseList(allowFields[i]->text()),parseList(blockFields[i]->text())};
    publish();
}

void HvFilterDialog::reject()
{
    showSettings();
    QDialog::reject();
}

void HvFilterDialog::publish()
{
    pb_fltrOnOff->setText(filters.active() ? tr("FLTR IS ON") : tr("FLTR IS OFF"));
    pb_fltrOnOff->setVisible(shortcutVisible);
    emit EmitSetFilter(filters);
}

void HvFilterDialog::SetSettings(const QString &settings,const QStringList &legacy)
{
    if (settings.startsWith("v2:"))
    {
        const auto json = QJsonDocument::fromJson(QByteArray::fromBase64(settings.mid(3).toLatin1())).object();
        filters.enabled = json.value("enabled").toBool();
        filters.allowWorked = json.value("allowWorked").toBool();
        filters.blockWorked = json.value("blockWorked").toBool();
        filters.filterUdp = json.value("udp").toBool();
        filters.filterAutoReplies = json.value("autoReplies").toBool();
        filters.protectRx = json.value("protectRx").toBool();
        shortcutVisible = json.value("shortcut").toBool(true);
        const auto entries = json.value("rules").toArray();
        for (int i = 0; i < DecodeFilters::Count && i < entries.size(); ++i)
        {
            const auto row = entries.at(i).toObject();
            filters.rules[i] = {parseList(row.value("allow").toString()),parseList(row.value("block").toString())};
        }
    }
    else if (!settings.isEmpty())
    {
        const QStringList previous = settings.split('#');
        filters.enabled = previous.value(11) == "1";
        filters.protectRx = filters.enabled;
        filters.filterUdp = previous.value(10) == "1";
        filters.blockWorked = previous.value(12) == "1";
        filters.filterAutoReplies = previous.value(14) == "1";
        shortcutVisible = previous.value(13) == "1";

        auto &messages = filters.rules[DecodeFilters::Message].allow;
        if (previous.value(7) == "1" || previous.value(8) == "1") messages << "^CQ";
        if (previous.value(8) == "1") messages << "RR73$" << "73$";
        messages << legacyMessages(previous.value(9));
        filters.rules[DecodeFilters::CallFragment].allow = legacyList(legacy.value(0));
        auto &calls = filters.rules[DecodeFilters::Callsign].allow;
        calls = legacyList(legacy.value(1));
        if (calls.isEmpty()) calls = legacyList(legacy.value(2));
        filters.rules[DecodeFilters::Locator].allow = legacyList(legacy.value(3));
        filters.rules[DecodeFilters::Country].allow = legacyList(legacy.value(4));
        filters.rules[DecodeFilters::Prefix].allow = legacyList(legacy.value(5));
        filters.rules[DecodeFilters::Country].block = legacyList(legacy.value(6));
        const char *continents[] = {"AF","AN","AS","EU","OC","NA","SA"};
        for (int i = 0; i < 7; ++i)
            if (previous.value(i) == "1") filters.rules[DecodeFilters::Continent].block << continents[i];
    }
    showSettings();
    publish();
}

QString HvFilterDialog::GetSettings() const
{
    QJsonArray rows;
    for (const auto &rule : filters.rules)
        rows.append(QJsonObject{{"allow",rule.allow.join(", ")},{"block",rule.block.join(", ")}});
    const QJsonObject json = {{"enabled",filters.enabled},{"allowWorked",filters.allowWorked},
                              {"blockWorked",filters.blockWorked},{"udp",filters.filterUdp},
                              {"autoReplies",filters.filterAutoReplies},{"protectRx",filters.protectRx},
                              {"shortcut",shortcutVisible},{"rules",rows}};
    return QStringLiteral("v2:")+QString::fromLatin1(QJsonDocument(json).toJson(QJsonDocument::Compact).toBase64());
}
