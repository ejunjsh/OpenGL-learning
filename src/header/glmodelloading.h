#pragma once

#include "glcamerabase.h"
#include "model.h"

#include <QOpenGLShaderProgram>
#include <QComboBox>
#include <QVector3D>

class QCheckBox;

class GLModelLoading : public GLCameraBase
{
    Q_OBJECT
public:
    explicit GLModelLoading(QWidget *parent = nullptr);
    ~GLModelLoading() override;

protected:
    void initializeGL() override;
    void paintGL() override;

private slots:
    void onModelSelected(int index);

private:
    void setupMenu();
    void loadModelFile(const QString &filePath);
    void drawLightCube(const QMatrix4x4 &projection, const QMatrix4x4 &view,
                       const QVector3D &lightPos, float lightScale);

    QOpenGLShaderProgram m_litProgram;    // 环境光 + 漫反射（默认），specular 可选叠加
    QOpenGLShaderProgram m_lightProgram;  // 发光光源立方体
    std::unique_ptr<Model> m_model;

    QComboBox *m_modelSelector = nullptr;
    QStringList m_modelPaths;
    QCheckBox *m_specularToggle = nullptr;
    bool m_useSpecular = false;

    bool m_modelHasSpecularMap = false;
    QVector3D m_modelOffset;       // 归一化平移（把模型中心移到原点）
    float m_modelScale = 1.0f;     // 归一化缩放（统一高度）
    float m_orbitRadius = 3.0f;

    GLuint m_lightVAO = 0;
    GLuint m_lightVBO = 0;
};
