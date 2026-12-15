/* MSHV MsDb
 * Copyright 2015 Hrisimir Hristov, LZ2HV
 * May be used under the terms of the GNU General Public License (GPL)
 */
#include "hvmsdb.h"
#include <QSaveFile>
//#include <QtGui>

MsDb::MsDb(QString path, QObject * parent )
        : QObject(parent)
{
    App_Path = path;

    sr_path = App_Path+"/settings/database/msloc_db.dbmh";

    ReadDb(sr_path,false);

    //q_Sort(db_data.begin().at(0), db_data.end().at(0));
    //qDebug()<<db_data.count();
    //qDebug()<<db_data.at(db_data.count()-1).at(0);
}

MsDb::~MsDb()
{
    //SaveDb();  2.35 stop close error no needed
    //qDebug()<<"save";
}
void MsDb::Refr65DeepSearchDb()//1.49 deep search 65
{
    QStringList list;
    QString dupe_call = "NO_7224_DupeC_identif";
    for (int j=0;  j < db_data.count(); ++j)
    {
        if (db_data.at(j).value(1).size()<4) continue;
    	QString str_call = db_data.at(j).at(0);    	
        if (str_call.contains("/")) continue;// remove all / for jt65 deep decode
        if (str_call == dupe_call) continue;// no dule calls
            dupe_call = str_call;
            	
        QString str_loc4 = db_data.at(j).at(1).mid(0,4);// 4char loc for jt65 deep decode 
        QString str = str_call+","+str_loc4;
        list.append(str);
    }
    emit Emit65DeepSearchDb(list);
}
namespace
{
QString dfKey(const QString &band,const QString &mode)
{
    return "DF="+band+"|"+mode+"|";
}
}
int MsDb::FindRow(const QString &call) const
{
    const QString key = call.trimmed().toUpper();
    if (key.isEmpty()) return -1;
    for (int i = 0; i < db_data.size(); ++i)
        if (db_data.at(i).first() == key) return i;
    return -1;
}
bool MsDb::SaveRow(int row,const QStringList &values)
{
    if (row < 0)
    {
        db_data.append(values);
        if (SaveDb()) return true;
        db_data.removeLast();
    }
    else
    {
        const auto previous = db_data.at(row);
        db_data[row] = values;
        if (SaveDb()) return true;
        db_data[row] = previous;
    }
    return false;
}
bool MsDb::SetToDbNew(QStringList list)
{
    if (list.size()<2 || list.at(0).trimmed().isEmpty()) return false;
    const QString call = list.at(0).trimmed().toUpper();
    const int row = FindRow(call);
    QStringList values = row < 0 ? QStringList{call,QString()} : db_data.at(row);
    values[1] = list.at(1);
    if (!SaveRow(row,values)) return false;
    Refr65DeepSearchDb();
    return true;
}
QString MsDb::CheckBD(QString call)
{
    const int row = FindRow(call);
    return row < 0 ? QString() : db_data.at(row).value(1);
}
bool MsDb::GetDf(const QString &call,const QString &band,const QString &mode,int &offset) const
{
    const int row = FindRow(call);
    if (row < 0) return false;
    const QString key = dfKey(band,mode);
    const auto &values = db_data.at(row);
    for (int i = 2; i < values.size(); ++i)
    {
        if (!values.at(i).startsWith(key)) continue;
        bool ok = false;
        const int value = values.at(i).mid(key.size()).toInt(&ok);
        if (!ok) return false;
        offset = value;
        return true;
    }
    return false;
}
bool MsDb::SaveDf(const QString &call,const QString &band,const QString &mode,int offset)
{
    const QString key = call.trimmed().toUpper();
    if (key.isEmpty()) return false;
    const int row = FindRow(key);
    QStringList values = row < 0 ? QStringList{key,QString()} : db_data.at(row);
    const QString field = dfKey(band,mode);
    for (int i = values.size()-1; i >= 2; --i)
        if (values.at(i).startsWith(field)) values.removeAt(i);
    values.append(field+QString::number(offset));
    return SaveRow(row,values);
}
void MsDb::SetNewDb(QString file)
{
    if (!file.isEmpty())
    {
        db_data.clear();
        ReadDb(file, true);
        Refr65DeepSearchDb();
    }
}
void MsDb::ReadDb(QString path_and_file, bool f_save)
{
    QFile file(path_and_file);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        file.setFileName(App_Path+"/settings/database/msloc_db");
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return;
        else
            f_save = true;
    }

    QStringList list;

    QTextStream in(&file);
    while (!in.atEnd())
    {
        QString str = in.readLine();
        if (!str.isEmpty())
        {
        	if (str.mid(0,2)=="//")	  continue;//2.85  //
        	if (str.mid(0,4)=="ZZZZ") continue;//ZZZZ
        	QStringList list_tt = str.split(",");
        	if (list_tt.count() > 1)
            {
                QStringList fields = {list_tt.at(0).trimmed().toUpper(),list_tt.at(1).trimmed().toUpper()};
                for (int i = 2; i < list_tt.size(); ++i)
                    if (list_tt.at(i).startsWith("DF=")) fields.append(list_tt.at(i));
                if (!fields.first().isEmpty()) list.append(fields.join(','));
           	}	
       	}            
    }
    //q_Sort(list.begin(), list.end());
    std::sort(list.begin(),list.end()); //qDebug()<<list;
    Insert_full_model(list);

    file.close();

    if (f_save)
        SaveDb();
}
void MsDb::Insert_full_model(QStringList list)
{
    if (!list.isEmpty())
    {
        QStringList list_t;
        QString line;
        for (QStringList::iterator it =  list.begin(); it != list.end(); ++it)
        {
            line = QString(*it);
            list_t = line.split(",");
 
            /*if (list_t.count() > 1)
            {
            	QStringList list_tt;
           		list_tt << list_t.at(0) << list_t.at(1);
            	db_data.append(list_tt);            	
           	}
            list_t.clear();*/
                        
            // org procedure to add BD            	
            db_data.append(list_t);
            list_t.clear();
            //end org procedure to add BD                 
        }
    }
}
bool MsDb::SaveDb()
{
    QSaveFile file(sr_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream out(&file);
    QString previousCall;
    for (const auto &row : db_data)
    {
        if (row.first() == previousCall) continue;
        previousCall = row.first();
        out << row.join(',') << "\n";
    }
    out.flush();
    return out.status() == QTextStream::Ok && file.commit();
}
