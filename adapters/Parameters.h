#pragma once
#include "Assembly.h"
#include <QJsonArray>

namespace zx {
// Bindable Feature fields are linear dimensions in mm. Component transforms,
// angular, integer and point data have separate semantics.
QStringList parameterFields(Kind kind);
QStringList parameterFields(const Feature& feature);
bool hasLinkedConstraints(const Component& c);
QJsonArray cutRows(const Feature& f);
Assembly machiningDemo();
double parameterField(const Feature&,const QString& field);
const double& parameterFieldRef(const Feature&,const QString& field);
// Resolve expressions transactionally, then use rebuild() for geometric checks.
void updateParameters(Assembly& a);
void validateParameters(const Assembly& a);
QJsonArray parameterRows(const Assembly& a);
QJsonArray bindingRows(const Component& c);
Assembly parametersDemo();
}
