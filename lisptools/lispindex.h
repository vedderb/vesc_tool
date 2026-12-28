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

#ifndef LISPINDEX_H
#define LISPINDEX_H

#include <QHash>
#include <QMultiHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

// The documentation and example code that VESC Tool has, in pieces: the functions with their signatures for the check,
// and all of it by the words of a request for the prompts of the Lisp assistant.
class LispIndex
{
public:
    enum Kind { Function, Section, Example, Glossary };

    struct Chunk {
        Kind kind = Function;
        QString name;
        QString source;
        QString text;
        // Of functions that have them in their documentation, and of examples from the functions they use
        QString platforms;
        QString firmware;
        // The controllers that a page is about, with commas between their names, when no other has what is in it
        QString hardware;
        // A function of a library among the packages that a page describes, such as io-read. Code has to import it, so
        // its name is not known without that.
        bool library = false;
        QString signature;
        // What is added to the documentation of a function for the Lisp assistant. It is shown after the signature and is not
        // searched, so that it changes nothing for requests that are not about the function.
        QString note;
        QHash<QString, int> terms;
        // The words of the name of a function or a section, which say more than the words of the text
        QSet<QString> nameTerms;
        int length = 0;
    };

    struct Hit {
        const Chunk *chunk;
        double score;
    };

    static LispIndex &instance();
    // Major and minor only, as a device reports no patch version
    static int compareVersions(const QString &a, const QString &b);

    // Reads the documents again when they or the package archive changed
    void update();
    // A function that differs between the platforms, as uart-start, has an entry for each of them. The platform
    // chooses among them, and without one it is the first.
    const Chunk *function(const QString &name, const QString &platform = QString()) const;
    const Chunk *section(const QString &name, const QString &platform) const;
    bool isKnown(const QString &name) const;
    // False when VESC Tool is built without the documentation and has not downloaded it
    bool hasDocs() const { return mHasDocs; }
    // The functions with documentation and the other names that LispBM has
    QStringList names() const;
    // What the documentation writes as a symbol, as 'indexed4 or as the first of a list such as '(thickness 3)
    const QSet<QString> &quotedSymbols() const { return mSymbols; }
    // If the documentation has it as the name of a pin, such as pin-ppm
    bool isPin(const QString &name) const { return mPins.contains(name); }
    // Only what the platform and firmware have, when they are given
    static bool isAvailable(const Chunk &chunk, const QString &platform, const QString &firmware);
    // How many letters to change to get from one name to the other
    static int editDistance(const QString &a, const QString &b);
    // The documented name or the one among others that is closest to a name when that is only spelled wrong, or nothing
    QString misspelled(const QString &name, const QSet<QString> &others) const;
    // The only function that is one letter from the name, or nothing
    QString oneLetterFrom(const QString &name, const QString &platform, const QString &firmware) const;
    QStringList similar(const QString &name, int num, const QString &platform = QString(),
                        const QString &firmware = QString()) const;
    // What only one controller has is left out, unless hardware names that controller
    QVector<Hit> search(const QString &query, const QSet<Kind> &kinds, int num, const QString &platform = QString(),
                        const QString &firmware = QString(), const QString &hardware = QString()) const;
    // The controllers that hardware names and that have something for what the text is about, by the search words
    // of their pages that the other pages seldom use, such as lamp for the outputs of one
    QString hardwareAbout(const QString &text, const QString &hardware) const;
    // The text without the names of the controllers that have a page
    QString withoutHardware(QString text) const;
    // The functions that only the controllers have that the text names
    QVector<const Chunk*> hardwareFunctions(const QString &text) const;
    // The documentation of the libraries among the packages, such as lib_tca9535, that the request names, by their
    // name or one of their functions: what each is and how it is imported first, then what fits the request best.
    // Code that uses a library does not bring it, as most requests about such code are about something else.
    QVector<const Chunk*> libraryParts(const QString &request) const;
    // The lines that import the libraries whose functions the code calls without importing them, as their
    // documentation has them
    QString libraryImports(const QString &code) const;
    // The init function of a library that the code imports and calls functions of, when the code and the context
    // never call it
    QString libraryInit(const QString &code, const QString &context) const;
    // If code cannot define a name: t, nil and the functions that LispBM and the device have. As a variable it stops the
    // code with an error, and as a parameter the function is used in place of the argument.
    bool isReserved(const QString &name, const QString &platform, const QString &firmware) const;
    // What names from other Lisps and languages are here
    static QString otherName(const QString &name);
    QString render(const Chunk *chunk, int maxChars) const;
    int size() const { return mChunks.size(); }

    static QStringList words(const QString &text);
    static QStringList symbols(const QString &code);

private:
    QVector<Chunk> mChunks;
    QHash<QString, int> mFunctions;
    bool mHasDocs = false;
    QMultiHash<QString, int> mOtherEntries;
    QSet<QString> mKeywords;
    QHash<QString, int> mDocFreq;
    QSet<QString> mPins;
    QSet<QString> mSymbols;
    // Of each controller with a page, what people search for that the page is about
    QHash<QString, QStringList> mHardwareKeywords;
    // A library among the packages with its documentation by heading. They are not among the chunks, so that
    // they are only found by their names and change nothing for other requests.
    struct Library {
        QString name;
        QString import;
        QStringList functions;
        QVector<Chunk> parts;
    };
    QVector<Library> mLibraries;
    double mAvgLength = 1.0;
    QString mKey;

    void add(Chunk c);
    void readDocs(const QStringList &paths);
    void readKnowledgeBase();
    void readLibraries();
    void readExamples();
    void addCode(const QString &code, const QString &source);
};

#endif // LISPINDEX_H
