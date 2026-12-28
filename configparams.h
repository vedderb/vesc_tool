/*
    Copyright 2016 - 2020 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

#ifndef CONFIGPARAMS_H
#define CONFIGPARAMS_H

#include <QObject>
#include <QHash>
#include <QStringList>
#include <QXmlStreamWriter>
#include <QXmlStreamReader>
#include "configparam.h"
#include "vbytearray.h"

class ConfigParams : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList changedParams READ getChangedParams NOTIFY changedParamsChanged)
public:
    explicit ConfigParams(QObject *parent = nullptr);
    Q_INVOKABLE void addParam(const QString &name, ConfigParam param);
    Q_INVOKABLE void deleteParam(const QString &name);
    Q_INVOKABLE void setUpdateOnly(const QString &name);
    Q_INVOKABLE QString getUpdateOnly();
    Q_INVOKABLE bool getUpdatesEnabled() const;
    Q_INVOKABLE void setUpdatesEnabled(bool updatesEnabled);
    Q_INVOKABLE void clearParams();
    Q_INVOKABLE void clearAll();

    Q_INVOKABLE bool hasParam(const QString &name);
    ConfigParam *getParam(const QString &name);
    Q_INVOKABLE ConfigParam getParamCopy(const QString &name) const;

    Q_INVOKABLE bool isParamDouble(const QString &name);
    Q_INVOKABLE bool isParamInt(const QString &name);
    Q_INVOKABLE bool isParamEnum(const QString &name);
    Q_INVOKABLE bool isParamQString(const QString &name);
    Q_INVOKABLE bool isParamBool(const QString &name);
    Q_INVOKABLE bool isParamBitfield(const QString &name);

    Q_INVOKABLE double getParamDouble(const QString &name);
    Q_INVOKABLE int getParamInt(const QString &name);
    Q_INVOKABLE int getParamEnum(const QString &name);
    Q_INVOKABLE QString getParamQString(const QString &name);
    Q_INVOKABLE bool getParamBool(const QString &name);
    Q_INVOKABLE QString getLongName(const QString &name);
    Q_INVOKABLE QString getDescription(const QString &name);

    Q_INVOKABLE double getParamMaxDouble(const QString &name);
    Q_INVOKABLE double getParamMinDouble(const QString &name);
    Q_INVOKABLE double getParamStepDouble(const QString &name);
    Q_INVOKABLE int getParamDecimalsDouble(const QString &name);
    Q_INVOKABLE int getParamMaxInt(const QString &name);
    Q_INVOKABLE int getParamMinInt(const QString &name);
    Q_INVOKABLE int getParamStepInt(const QString &name);
    Q_INVOKABLE int getParamMaxLen(const QString &name);
    Q_INVOKABLE QStringList getParamEnumNames(const QString &name);
    Q_INVOKABLE QString getParamEnumName(const QString &name);
    Q_INVOKABLE double getParamEditorScale(const QString &name);
    Q_INVOKABLE QString getParamSuffix(const QString &name);
    Q_INVOKABLE bool getParamEditAsPercentage(const QString &name);
    Q_INVOKABLE bool getParamShowDisplay(const QString &name);
    Q_INVOKABLE bool getParamTransmittable(const QString &name);

    Q_INVOKABLE QStringList getParamOrder() const;
    Q_INVOKABLE QStringList getChangedParams();
    Q_INVOKABLE QString getParamValueString(const QString &name);
    Q_INVOKABLE QString enumLabel(const QString &enumName);
    Q_INVOKABLE ConfigParams *getReference();
    void storeReference();
    void recordWrite();
    void confirmWrite();
    void setParamOrder(const QStringList &order);

    QWidget *getEditor(const QString &name, QWidget *parent = nullptr);

    void getParamSerial(VByteArray &vb, const QString &name);
    void setParamSerial(VByteArray &vb, const QString &name, QObject *src = nullptr);

    QStringList getSerializeOrder() const;
    void setSerializeOrder(const QStringList &serializeOrder);
    void clearSerializeOrder();
    // The XML file has <SerOrder signature="2"> then. The configurations of the motor controllers have it from firmware 8.00
    // on. Custom configurations can not have it as long as they are used with VESC Tool 7.00 or older, which makes the
    // signature without the scales.
    bool getScalesInSignature() const;
    void setScalesInSignature(bool scalesInSignature);

    Q_INVOKABLE void serialize(VByteArray &vb);
    Q_INVOKABLE bool deSerialize(VByteArray &vb);

    void getXML(QXmlStreamWriter &stream, QString configName);
    bool setXML(QXmlStreamReader &stream, QString configName);
    Q_INVOKABLE bool saveXml(QString fileName, QString configName);
    Q_INVOKABLE bool loadXml(QString fileName, QString configName);
    QString xmlStatus();
    QString saveCompressed(QString configName);
    bool loadCompressed(QString data, QString configName);

    void getParamsXML(QXmlStreamWriter &stream);
    bool setParamsXML(QXmlStreamReader &stream);
    bool saveParamsXml(QString fileName);
    bool loadParamsXml(QString fileName);
    QByteArray getCompressedParamsXml();
    bool loadCompressedParamsXml(QByteArray data);

    bool saveCDefines(const QString &fileName, bool wrapIfdef = false);

    QStringList checkDifference(ConfigParams *config, bool editorSteps = false);

    quint32 getSignature();

    // Parameter grouping
    void setGrouping(QList<QPair<QString, QList<QPair<QString, QStringList>>>> grouping);
    QList<QPair<QString, QList<QPair<QString, QStringList>>>> getGrouping() const;
    Q_INVOKABLE QStringList getParamGroups();
    Q_INVOKABLE QStringList getParamSubgroups(QString group);
    Q_INVOKABLE QStringList getParamsFromSubgroup(QString group, QString subgroup);
    void clearParamGroups();
    bool removeParamGroup(QString group);
    bool clearParamGroup(QString group);
    bool removeParamSubgroup(QString group, QString subgroup);
    bool clearParamSubgroup(QString group, QString subgroup);
    bool removeParamFromSubgroup(QString group, QString subgroup, QString param);
    void addParamGroup(QString groupName);
    bool addParamSubgroup(QString group, QString subgroupName);
    bool addParamToSubgroup(QString group, QString subgroup, QString param);
    bool moveGroupUp(QString group);
    bool moveGroupDown(QString group);
    bool moveSubgroupUp(QString group, QString subgroup);
    bool moveSubgroupDown(QString group, QString subgroup);
    bool moveSubgroupParamUp(QString group, QString subgroup, QString param);
    bool moveSubgroupParamDown(QString group, QString subgroup, QString param);
    bool renameGroup(QString group, QString newName);
    bool renameSubgroup(QString group, QString subgroup, QString newName);
    bool renameSubgroupParam(QString group, QString subgroup, QString param, QString newName);

    // Operators
    ConfigParams& operator=(const ConfigParams &other);

    int getConfigVersion() const;

    bool getStoreConfigVersion() const;
    void setStoreConfigVersion(bool storeConfigVersion);

    int updateCnt() const;

    Q_INVOKABLE static bool testXml(QString fileName, QString configName);

signals:
    void paramChangedDouble(QObject *src, QString name, double newParam);
    void paramChangedInt(QObject *src, QString name, int newParam);
    void paramChangedEnum(QObject *src, QString name, int newParam);
    void paramChangedQString(QObject *src, QString name, QString newParam);
    void paramChangedBool(QObject *src, QString name, bool newParam);
    void updateRequested();
    void updateRequestDefault();
    void updated();
    void savingXml();
    void referenceStored();
    void writeConfirmed();
    void paramChanged(QObject *src, QString name);
    void changedParamsChanged();

public slots:
    void updateParamDouble(QString name, double param, QObject *src = nullptr);
    void updateParamInt(QString name, int param, QObject *src = nullptr);
    void updateParamEnum(QString name, int param, QObject *src = nullptr);
    void updateParamString(QString name, QString param, QObject *src = nullptr);
    void updateParamBool(QString name, bool param, QObject *src = nullptr);
    void updateParamFromOther(QString name, const ConfigParam &other, QObject *src);
    void requestUpdate();
    void requestUpdateDefault();
    void updateDone();

private:
    QHash<QString, ConfigParam> mParams;
    QStringList mParamList;
    QString mUpdateOnlyName;
    bool mUpdatesEnabled;
    QStringList mSerializeOrder;
    bool mScalesInSignature;
    QString mXmlStatus;
    QList<QPair<QString, QList<QPair<QString, QStringList>>>> mParamGrouping;
    int mConfigVersion;
    int mUpdateCnt;
    ConfigParams *mReference;
    QHash<QString, ConfigParam> mWrittenParams;
    QStringList mChangedParams;
    bool mChangedUpdatePending;

    void scheduleChangedUpdate();
    void updateChangedParams();

    bool almostEqual(float A, float B, float eps);

};

#endif // CONFIGPARAMS_H
