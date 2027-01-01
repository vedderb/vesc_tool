/*
    Copyright 2019 Benjamin Vedder	benjamin@vedder.se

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

#include "vesc3dview.h"
#include "qquaternion.h"

#include <QTimer>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <cmath>
#include <QFile>
#include <QDebug>

// Position, normal, outline direction, color and texture coordinates
static const int vertexFloats = 14;

Vesc3DView::Vesc3DView(QWidget *parent) : QOpenGLWidget(parent)
{
    mXRot = 0;
    mYRot = 0;
    mZRot = 0;

    mQ0 = 1.0;
    mQ1 = 0.0;
    mQ2 = 0.0;
    mQ3 = 0.0;
    mUseQuaternions = false;

    mBgColor = palette().color(QPalette::Window);

    mTexture = nullptr;
    mProgram = nullptr;
    mVertexCount = 0;

    // Multisampling
    QSurfaceFormat format;
    format.setSamples(4);
    format.setAlphaBufferSize(8);
    setFormat(format);
}

Vesc3DView::~Vesc3DView()
{
    makeCurrent();
    mVbo.destroy();
    delete mTexture;
    delete mProgram;
    doneCurrent();
}

void Vesc3DView::setBgColor(double r, double g, double b, double a)
{
    mBgColor.setRedF(r);
    mBgColor.setGreenF(g);
    mBgColor.setBlueF(b);
    mBgColor.setAlphaF(a);
}

QSize Vesc3DView::minimumSizeHint() const
{
    return QSize(0, 0);
}

QSize Vesc3DView::sizeHint() const
{
    return QSize(0, 0);
}

void Vesc3DView::setRollPitchYaw(double roll, double pitch, double yaw)
{
    mXRot = float(roll);
    mYRot = float(pitch);
    mZRot = float(yaw);
    mUseQuaternions = false;
    updateUsingTimer();
}

void Vesc3DView::setQuanternions(float q0, float q1, float q2, float q3)
{
    mQ0 = q0;
    mQ1 = q1;
    mQ2 = q2;
    mQ3 = q3;
    mUseQuaternions = true;
    updateUsingTimer();
}

void Vesc3DView::initializeGL()
{
    initializeOpenGLFunctions();

    makeObject();

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    QOpenGLShader *vshader = new QOpenGLShader(QOpenGLShader::Vertex, this);
    const char *vsrc =
            "attribute highp vec4 vertex;\n"
            "attribute mediump vec3 normal;\n"
            "attribute mediump vec3 outlineDir;\n"
            "attribute mediump vec3 color;\n"
            "attribute mediump vec2 texCoord;\n"
            "uniform highp mat4 matrix;\n"
            "uniform mediump mat3 normalMatrix;\n"
            "uniform mediump vec2 outline;\n"
            "varying mediump vec3 n;\n"
            "varying mediump vec3 c;\n"
            "varying mediump vec2 texc;\n"
            "void main(void)\n"
            "{\n"
            "    gl_Position = matrix * vertex;\n"
            "    gl_Position.xy += (normalMatrix * outlineDir).xy * outline * gl_Position.w;\n"
            "    gl_Position.z += (outline.x > 0.0 ? 0.002 : 0.0) * gl_Position.w;\n"
            "    n = normalMatrix * normal;\n"
            "    c = color;\n"
            "    texc = texCoord;\n"
            "}\n";
    vshader->compileSourceCode(vsrc);

    QOpenGLShader *fshader = new QOpenGLShader(QOpenGLShader::Fragment, this);
    const char *fsrc =
            "uniform sampler2D texture;\n"
            "uniform mediump vec2 outline;\n"
            "varying mediump vec3 n;\n"
            "varying mediump vec3 c;\n"
            "varying mediump vec2 texc;\n"
            "void main(void)\n"
            "{\n"
            "    mediump vec4 logo = texture2D(texture, texc);\n"
            "    logo *= step(abs(texc.x - 0.5), 0.5) * step(abs(texc.y - 0.5), 0.5);\n"
            "    mediump vec3 norm = normalize(n);\n"
            "    mediump float d = dot(norm, normalize(vec3(-0.35, 0.75, 0.55)));\n"
            "    mediump float k = mix(0.62, 1.0, smoothstep(-0.3, 0.8, d));\n"
            "    mediump float rim = 1.0 - abs(norm.z);\n"
            "    mediump vec3 col = (c * (1.0 - logo.a) + logo.rgb) * k + 0.05 * k * k + 0.09 * rim * rim * rim;\n"
            "    gl_FragColor = outline.x > 0.0 ? vec4(0.02, 0.02, 0.025, 1.0) : vec4(col, 1.0);\n"
            "}\n";
    fshader->compileSourceCode(fsrc);

    mProgram = new QOpenGLShaderProgram;
    mProgram->addShader(vshader);
    mProgram->addShader(fshader);
    mProgram->bindAttributeLocation("vertex", 0);
    mProgram->bindAttributeLocation("normal", 1);
    mProgram->bindAttributeLocation("outlineDir", 2);
    mProgram->bindAttributeLocation("color", 3);
    mProgram->bindAttributeLocation("texCoord", 4);
    mProgram->link();

    mProgram->bind();
    mProgram->setUniformValue("texture", 0);
}

void Vesc3DView::paintGL()
{
    glClearColor(mBgColor.redF(), mBgColor.greenF(), mBgColor.blueF(), mBgColor.alphaF());
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!mProgram || !mProgram->bind()) {
        return;
    }

    if (!mVbo.bind()) {
        mProgram->release();
        return;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    mTexture->bind();

    QMatrix4x4 p;
    double aspect = double(width()) / double(height() ? height() : 1);
    p.perspective(30.0 / qMin(aspect, 1.0), aspect, 0.5, 5.0);

    QMatrix4x4 m;
    m.translate(0.0f, 0.0f, -1.2f);
    m.rotate(180, 0.0f, 1.0f, 0.0f);
    m.rotate(180, 0.0f, 0.0f, 1.0f);

    if (mUseQuaternions) {
        // TODO: Test if this works...
        m.rotate(QQuaternion(mQ0, mQ1, mQ2, mQ3));
    } else {
        m.rotate(mZRot, 0.0f, 1.0f, 0.0f);
        m.rotate(mYRot, 1.0f, 0.0f, 0.0f);
        m.rotate(mXRot, 0.0f, 0.0f, 1.0f);
    }

    // The model is in mm, with y up and the nose to -z. Scaled to fit the view in any orientation.
    m.rotate(180, 1.0f, 0.0f, 0.0f);
    mProgram->setUniformValue("normalMatrix", m.normalMatrix());
    m.scale(0.00186f);
    mProgram->setUniformValue("matrix", p * m);

    for (int i = 0; i < 5; ++i) {
        mProgram->enableAttributeArray(i);
    }
    const int stride = vertexFloats * sizeof(GLfloat);
    mProgram->setAttributeBuffer(0, GL_FLOAT, 0, 3, stride);
    mProgram->setAttributeBuffer(1, GL_FLOAT, 3 * sizeof(GLfloat), 3, stride);
    mProgram->setAttributeBuffer(2, GL_FLOAT, 6 * sizeof(GLfloat), 3, stride);
    mProgram->setAttributeBuffer(3, GL_FLOAT, 9 * sizeof(GLfloat), 3, stride);
    mProgram->setAttributeBuffer(4, GL_FLOAT, 12 * sizeof(GLfloat), 2, stride);

    // Outline: back faces pushed out along their outline directions and slightly back
    float outline = qMin(width(), height()) / 100.0f;
    glCullFace(GL_FRONT);
    mProgram->setUniformValue("outline", QVector2D(outline / width(), outline / height()));
    glDrawArrays(GL_TRIANGLES, 0, mVertexCount);

    glCullFace(GL_BACK);
    mProgram->setUniformValue("outline", QVector2D());
    glDrawArrays(GL_TRIANGLES, 0, mVertexCount);

    for (int i = 0; i < 5; ++i) {
        mProgram->disableAttributeArray(i);
    }
    mVbo.release();
    mProgram->release();
}

void Vesc3DView::makeObject()
{
    // Only supports what the model uses of the OBJ format
    QVector<QVector3D> positions;
    QVector<QVector3D> outlineDirs;
    QVector<QVector2D> texCoords;
    QHash<QByteArray, QVector3D> colors;
    QByteArray material;
    QVector<GLfloat> vertData;

    // The materials first, as the faces look up their colors
    for (const char *path : {":/res/3d/paper_plane.mtl", ":/res/3d/paper_plane.obj"}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "Could not open" << path;
            continue;
        }

        for (const QByteArray &line : file.readAll().split('\n')) {
            const QList<QByteArray> words = line.simplified().split(' ');
            const QByteArray type = words[0];
            const QVector3D vec(words.value(1).toFloat(), words.value(2).toFloat(), words.value(3).toFloat());

            if (type == "newmtl" || type == "usemtl") {
                material = words.value(1);
            } else if (type == "Kd") {
                colors[material] = vec;
            } else if (type == "v") {
                positions << vec;
            } else if (type == "vn") {
                outlineDirs << vec;
            } else if (type == "vt") {
                texCoords << QVector2D(vec.x(), 1.0f - vec.y()); // From the top, as the image
            } else if (type == "f") {
                QVector<QVector3D> pos;
                QVector<QVector3D> outline;
                QVector<QVector2D> tex;
                for (const QByteArray &corner : words.mid(1)) {
                    const QList<QByteArray> nums = corner.split('/');
                    pos << positions.value(nums[0].toInt() - 1);
                    // Outside the logo if there are none
                    tex << texCoords.value(nums.value(1).toInt() - 1, QVector2D(-1.0f, -1.0f));
                    outline << outlineDirs.value(nums.value(2).toInt() - 1);
                }

                const QVector3D color = colors.value(material);
                for (int i = 1; i < pos.size() - 1; i++) {
                    const QVector3D normal = QVector3D::normal(pos[0], pos[i], pos[i + 1]);
                    for (int j : {0, i, i + 1}) {
                        vertData << pos[j].x() << pos[j].y() << pos[j].z()
                                 << normal.x() << normal.y() << normal.z()
                                 << outline[j].x() << outline[j].y() << outline[j].z()
                                 << color.x() << color.y() << color.z()
                                 << tex[j].x() << tex[j].y();
                    }
                }
            }
        }
    }
    mVertexCount = vertData.size() / vertexFloats;

    // The logo with dark text for the white paper, without the line with the edition below it and
    // with a border for smooth edges. The texture coordinates of the model are for this cutout.
    const int border = 12;
    QImage logo = QImage(":/res/+theme_light/logo.png").convertToFormat(QImage::Format_RGBA8888);
    logo = logo.copy(0, 0, logo.width(), 250);
    logo = logo.copy(logo.rect().adjusted(-border, -border, border, border));

    // Powers of two, as OpenGL ES 2 has no mipmaps for other sizes
    logo = logo.scaled(1024, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Premultiplied, as the black of transparent pixels would darken the edges of the logo.
    // QOpenGLTexture would convert it back.
    logo = logo.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    logo.reinterpretAsFormat(QImage::Format_RGBA8888);
    mTexture = new QOpenGLTexture(logo);
    mTexture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
    mTexture->setMagnificationFilter(QOpenGLTexture::Linear);
    mTexture->setWrapMode(QOpenGLTexture::ClampToEdge);

    mVbo.create();
    mVbo.bind();
    mVbo.allocate(vertData.constData(), vertData.count() * sizeof(GLfloat));
}

void Vesc3DView::updateUsingTimer()
{
    QTimer::singleShot(1, this, [this]() {
        update();
    });
}
