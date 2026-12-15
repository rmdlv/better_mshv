/* MSHV FilterDialog
 * Copyright 2020 Hrisimir Hristov, LZ2HV
 * May be used under the terms of the GNU General Public License (GPL)
 */
#ifndef HVFILTERDIALOG_H
#define HVFILTERDIALOG_H

#include <QDialog>
#include "decodefilters.h"

class QCheckBox;
class QLineEdit;
class QPushButton;

class HvFilterDialog : public QDialog
{
    Q_OBJECT
public:
    HvFilterDialog(bool dark,QWidget *parent);
    void SetFont(QFont font);
    void SetCountries(const QStringList &countries);
    void SetSettings(const QString &settings,const QStringList &legacy);
    QString GetSettings() const;
    QPushButton *pb_fltrOnOff;

signals:
    void EmitSetFilter(const DecodeFilters &rules);

private:
    void apply();
    void showSettings();
    void publish();
    void reject() override;

    DecodeFilters filters;
    QLineEdit *allowFields[DecodeFilters::Count];
    QLineEdit *blockFields[DecodeFilters::Count];
    QCheckBox *enabled;
    QCheckBox *allowWorked;
    QCheckBox *blockWorked;
    QCheckBox *filterUdp;
    QCheckBox *filterAutoReplies;
    QCheckBox *protectRx;
    QCheckBox *showShortcut;
    bool shortcutVisible = true;
};

#endif
