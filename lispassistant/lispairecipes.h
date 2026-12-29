/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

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

#ifndef LISPAIRECIPES_H
#define LISPAIRECIPES_H

#include <QPair>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

// The examples for the prompts, from recipes/
namespace LispAiRecipes {

// Short examples that run, for what is often asked. Small models follow them closely, while pieces of packages that
// only share words with the request lead them astray. Each file starts with its title and when to use it, as a
// regular expression for the request and the ID of the task. After that can come the examples that it takes the place of.
struct Recipe {
    QString title;
    QRegularExpression when;
    // The files of examples that it takes the place of, as it does the same and more. Models mix two of them up.
    QStringList instead;
    QString code;
    // A function to use in code and not a way to do something, from a file with util_ at the start of its name
    bool helper = false;
    // For drawing on a display, from a file with disp_ at the start of its name
    bool display = false;
    // Only for VESC Express, from a file with esp_ at the start of its name
    bool express = false;
    QString file;
    // The same in C, from a file with the same name that ends with .c, for requests that are answered in C
    QString c;
};

const QVector<Recipe> &recipes();

// What starts the display of a dash and the function button-read for its buttons, see LispAiPrompt::dash
QStringList dashCode(const QString &dash);

// If one of the recipes has the name as a symbol
bool recipeHasSymbol(const QString &name);

// The functions of the helper recipes by their names
QVector<QPair<QString, QString>> helperFunctions();

} // namespace LispAiRecipes

#endif // LISPAIRECIPES_H
