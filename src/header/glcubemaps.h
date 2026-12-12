#pragma once

#include "glcamerabase.h"
#include "model.h"
#include <QOpenGLShaderProgram>
#include <QStringList>
#include <memory>

class QCheckBox;

// ============================================================================
// Cubemaps（立方体贴图）— 课程第一个例子：天空盒
//   用 6 张面纹理创建 GL_TEXTURE_CUBE_MAP，以方向向量采样渲染天空盒。
//   当前保留课程原貌：先渲染天空盒 + 关闭深度写入；
//   天空盒跟随摄像机移动的问题（view 平移）尚未修复。
// ============================================================================

class GLCubemaps : public GLCameraBase
{
    Q_OBJECT
public:
    explicit GLCubemaps(QWidget *parent = nullptr);
    ~GLCubemaps() override;

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    void setupMenu();
    GLuint loadCubemap(const QStringList &faces);
    void drawSkybox(const QMatrix4x4 &projection, const QMatrix4x4 &view);
    void drawCubes(const QMatrix4x4 &projection, const QMatrix4x4 &view);

    GLuint m_skyboxVAO = 0;
    GLuint m_skyboxVBO = 0;
    GLuint m_cubemapTexture = 0;

    // 场景中的木箱立方体（课程演示：两个 container 立方体）
    GLuint m_cubeVAO = 0;
    GLuint m_cubeVBO = 0;
    GLuint m_cubeTexture = 0;

    // 反射/折射立方体（位置 + 法线）
    GLuint m_reflectVAO = 0;
    GLuint m_reflectVBO = 0;

    // 背包/纳米战甲模型（objects/ 目录，几何体切换用）
    std::unique_ptr<Model> m_backpack;
    std::unique_ptr<Model> m_nanosuit;
    float m_backpackScale = 1.0f;
    float m_backpackYOffset = 0.0f;
    float m_nanosuitScale = 1.0f;
    float m_nanosuitYOffset = 0.0f;

    QOpenGLShaderProgram *m_skyboxProgram = nullptr;
    QOpenGLShaderProgram *m_cubeProgram = nullptr;
    QOpenGLShaderProgram *m_reflectProgram = nullptr;
    QOpenGLShaderProgram *m_refmapProgram = nullptr;

    // ---- UI ----
    QCheckBox *m_fixSkyboxToggle = nullptr;
    bool m_fixSkybox = false;   // 天空盒是否固定在相机上（教程修复）
    QCheckBox *m_renderLastToggle = nullptr;
    bool m_renderLast = false;  // 优化版：最后渲染天空盒（early-z 剔除）

    // 材质模式：0 = Texture, 1 = Reflection, 2 = Refraction, 3 = Reflection Map
    QCheckBox *m_modeTexture = nullptr;
    QCheckBox *m_modeReflection = nullptr;
    QCheckBox *m_modeRefraction = nullptr;
    QCheckBox *m_modeRefMap = nullptr;
    int m_cubeMode = 0;

    // 几何体三选一：0 = Cube, 1 = Backpack, 2 = Nanosuit
    QCheckBox *m_geoCube = nullptr;
    QCheckBox *m_geoBackpack = nullptr;
    QCheckBox *m_geoNanosuit = nullptr;
    int m_geoMode = 0;

    // 贴图 V 方向由 Model 构造参数 mirrorImage 指定（见 initializeGL 的模型加载）
};
