/*
    Copyright 2026 Lukas Hrazky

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

.import QtQml 2.15 as QtQml
.import "RootContext.js" as RootContext

// Bundles get the root context, so that they cannot use the names of the QML
// creating them, which are not an interface. Single-file UIs keep the context
// of the caller for compatibility. Only bundles are loaded from a main.qml,
// see DeviceUiCache.
function create(url, parent, name) {
    var isBundle = url.endsWith("/main.qml")
    var comp = isBundle ? RootContext.createComponent(url) : Qt.createComponent(url)
    if (comp.status !== QtQml.Component.Ready) {
        throw new Error(name + ": " + comp.errorString())
    }

    var obj = comp.createObject(parent)
    if (obj === null) {
        throw new Error(name + ": " + comp.errorString())
    }

    return obj
}
