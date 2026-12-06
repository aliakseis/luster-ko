#pragma once

#include <QString>
#include <QVariant>
#include <QStringList>

struct ParameterInfo {
    QString name;
    QString fullName;
    QString kind; // POSITIONAL_OR_KEYWORD etc.
    QString description;
    QVariant defaultValue;
    QString annotation; // Python annotation representation
    QStringList choices; // Literal values or Enum member names
    bool enumChoices = false;
    bool allowsNone = false;
    bool hasDefault = false;
};

struct FunctionInfo {
    QString name;
    QString fullName;
    QString signature;
    QString doc;
    std::vector<ParameterInfo> parameters;
    
    bool selectionAware() const
    {
        if (parameters.size() < 2)
            return false;
        return parameters[0].annotation == "<class 'tuple'>" && parameters[1].annotation == "<class 'numpy.ndarray'>";
    }
    bool isCreatingFunction() const
    {
        if (parameters.empty())
            return false;
        const int imageIndex = (parameters[0].annotation == "<class 'tuple'>") ? 1 : 0;
        return parameters.size() <= imageIndex || parameters[imageIndex].annotation != "<class 'numpy.ndarray'>";
    }
    bool usesMarkup() const
    {
        if (parameters.size() < 2)
            return false;
        const int markupIndex = (parameters[0].annotation == "<class 'tuple'>") ? 2 : 1;
        return parameters.size() > markupIndex && parameters[markupIndex].annotation == "<class 'numpy.ndarray'>";
    }

};
