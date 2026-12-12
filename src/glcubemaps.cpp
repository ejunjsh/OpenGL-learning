#include "header/glcubemaps.h"
#include <QMatrix4x4>
#include <QImage>
#include <QByteArray>
#include <QCheckBox>
#include <QVBoxLayout>
#include <QDebug>
#include <limits>

// ============================================================================
// 包围盒自动缩放：把模型高度统一缩到 targetHeight，并居中在原点
//   outYOffset 为世界单位下的 Y 平移量（需在 scale 之后应用）
// ============================================================================

static void fitModelToHeight(const std::unique_ptr<Model> &model, float targetHeight,
                             float &outScale, float &outYOffset)
{
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    for (const Mesh &mesh : model->meshes)
        for (const Vertex &v : mesh.vertices) {
            minY = qMin(minY, v.Position.y());
            maxY = qMax(maxY, v.Position.y());
        }
    const float height = maxY - minY;
    outScale = (height > 0.0f) ? targetHeight / height : 1.0f;
    outYOffset = -((minY + maxY) * 0.5f) * outScale;
}

// ============================================================================
// 构造 / 析构
// ============================================================================

GLCubemaps::GLCubemaps(QWidget *parent)
    : GLCameraBase(parent),
      m_skyboxProgram(new QOpenGLShaderProgram(this)),
      m_cubeProgram(new QOpenGLShaderProgram(this)),
      m_reflectProgram(new QOpenGLShaderProgram(this)),
      m_refmapProgram(new QOpenGLShaderProgram(this))
{
    setName("Cubemaps");

    // 源代码默认相机位置：站在木箱（原点）外 2.5 米处
    m_camera->setPosition(QVector3D(0.0f, 0.0f, 3.0f));

    setupMenu();
}

// ============================================================================
// 菜单：天空盒固定在相机上（教程修复问题①的开关）
// ============================================================================

void GLCubemaps::setupMenu()
{
    QFrame *menu = getMenuPanel();
    QVBoxLayout *menuLayout = new QVBoxLayout(menu);

    m_fixSkyboxToggle = new QCheckBox("Fix Skybox to Camera", menu);
    menuLayout->addWidget(m_fixSkyboxToggle);

    m_renderLastToggle = new QCheckBox("Render Skybox Last (Opt.)", menu);
    menuLayout->addWidget(m_renderLastToggle);

    // ---- 材质模式（互斥四选一）----
    m_modeTexture    = new QCheckBox("Texture",        menu);
    m_modeReflection = new QCheckBox("Reflection",     menu);
    m_modeRefraction = new QCheckBox("Refraction",     menu);
    m_modeRefMap     = new QCheckBox("Reflection Map", menu);

    m_modeTexture->setChecked(true);

    menuLayout->addWidget(m_modeTexture);
    menuLayout->addWidget(m_modeReflection);
    menuLayout->addWidget(m_modeRefraction);
    menuLayout->addWidget(m_modeRefMap);

    QList<QCheckBox*> modes = {m_modeTexture, m_modeReflection, m_modeRefraction,
                               m_modeRefMap};
    for (int i = 0; i < modes.size(); ++i) {
        connect(modes[i], &QCheckBox::clicked, this, [this, i, modes](bool checked) {
            if (!checked) { modes[i]->setChecked(true); return; }
            for (int j = 0; j < modes.size(); ++j)
                if (j != i) modes[j]->setChecked(false);
            // 反射贴图模式需要模型自带贴图，立方体时自动切到背包
            if (i == 3 && m_geoMode == 0)
                m_geoBackpack->setChecked(true);
            m_cubeMode = i;
        });
    }

    connect(m_fixSkyboxToggle, &QCheckBox::toggled, this, [this](bool checked) {
        m_fixSkybox = checked;
    });

    connect(m_renderLastToggle, &QCheckBox::toggled, this, [this](bool checked) {
        m_renderLast = checked;
    });

    // ---- 几何体（互斥三选一）----
    m_geoCube     = new QCheckBox("Cube",     menu);
    m_geoBackpack = new QCheckBox("Backpack", menu);
    m_geoNanosuit = new QCheckBox("Nanosuit", menu);

    m_geoCube->setChecked(true);

    menuLayout->addWidget(m_geoCube);
    menuLayout->addWidget(m_geoBackpack);
    menuLayout->addWidget(m_geoNanosuit);

    menuLayout->addStretch();

    QList<QCheckBox*> geometries = {m_geoCube, m_geoBackpack, m_geoNanosuit};
    for (int i = 0; i < geometries.size(); ++i) {
        connect(geometries[i], &QCheckBox::clicked, this,
                [this, i, geometries](bool checked) {
            if (!checked) { geometries[i]->setChecked(true); return; }
            for (int j = 0; j < geometries.size(); ++j)
                if (j != i) geometries[j]->setChecked(false);
            m_geoMode = i;
        });
    }
}

GLCubemaps::~GLCubemaps()
{
    makeCurrent();
    glDeleteVertexArrays(1, &m_skyboxVAO);
    glDeleteBuffers(1, &m_skyboxVBO);
    glDeleteTextures(1, &m_cubemapTexture);
    glDeleteVertexArrays(1, &m_cubeVAO);
    glDeleteBuffers(1, &m_cubeVBO);
    glDeleteTextures(1, &m_cubeTexture);
    glDeleteVertexArrays(1, &m_reflectVAO);
    glDeleteBuffers(1, &m_reflectVBO);
    m_skyboxProgram->removeAllShaders();
    m_cubeProgram->removeAllShaders();
    m_reflectProgram->removeAllShaders();
    m_refmapProgram->removeAllShaders();
    m_backpack.reset();
    m_nanosuit.reset();
    doneCurrent();
}

// ============================================================================
// 加载立方体贴图
//   6 张面顺序必须与 GL_TEXTURE_CUBE_MAP_POSITIVE_X + i 对应：
//   +X(right) -X(left) +Y(top) -Y(bottom) +Z(front) -Z(back)
// ============================================================================

GLuint GLCubemaps::loadCubemap(const QStringList &faces)
{
    GLuint textureID = 0;
    glGenTextures(1, &textureID);
    glBindTexture(GL_TEXTURE_CUBE_MAP, textureID);

    for (int i = 0; i < faces.size(); ++i)
    {
        QImage image(faces[i]);
        if (image.isNull()) {
            qWarning() << "Failed to load cubemap face:" << faces[i];
            continue;
        }
        image = image.convertToFormat(QImage::Format_RGB888);

        // Qt 的扫描行可能按 4 字节对齐补 padding，RGB 三通道时重排成紧密数据
        const int rowBytes = image.width() * 3;
        QByteArray tightData;
        const uchar *pixelData = image.constBits();
        if (image.bytesPerLine() != rowBytes) {
            tightData.reserve(rowBytes * image.height());
            for (int y = 0; y < image.height(); ++y)
                tightData.append(reinterpret_cast<const char*>(image.constScanLine(y)),
                                 rowBytes);
            pixelData = reinterpret_cast<const uchar*>(tightData.constData());
        }

        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB,
                     image.width(), image.height(), 0,
                     GL_RGB, GL_UNSIGNED_BYTE, pixelData);
    }

    // 三轴 wrap 都要 CLAMP_TO_EDGE：消除相邻面之间的接缝（绿线）
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return textureID;
}

// ============================================================================
// initializeGL
// ============================================================================

void GLCubemaps::initializeGL()
{
    GLBase::initializeGL();

    glEnable(GL_DEPTH_TEST);

    // ---- 天空盒着色器 ----
    if (!m_skyboxProgram->addShaderFromSourceFile(QOpenGLShader::Vertex,
                                    "shaders/cubemaps/cubemaps_skybox.vert") ||
        !m_skyboxProgram->addShaderFromSourceFile(QOpenGLShader::Fragment,
                                    "shaders/cubemaps/cubemaps_skybox.frag"))
    {
        qFatal("Failed to compile cubemaps skybox shader");
    }
    if (!m_skyboxProgram->link())
        qFatal("Failed to link cubemaps skybox shader");

    // ---- 木箱立方体着色器 ----
    if (!m_cubeProgram->addShaderFromSourceFile(QOpenGLShader::Vertex,
                                    "shaders/cubemaps/cubemaps_cube.vert") ||
        !m_cubeProgram->addShaderFromSourceFile(QOpenGLShader::Fragment,
                                    "shaders/cubemaps/cubemaps_cube.frag"))
    {
        qFatal("Failed to compile cubemaps cube shader");
    }
    if (!m_cubeProgram->link())
        qFatal("Failed to link cubemaps cube shader");

    // ---- 反射/折射着色器 ----
    if (!m_reflectProgram->addShaderFromSourceFile(QOpenGLShader::Vertex,
                                    "shaders/cubemaps/cubemaps_reflect.vert") ||
        !m_reflectProgram->addShaderFromSourceFile(QOpenGLShader::Fragment,
                                    "shaders/cubemaps/cubemaps_reflect.frag"))
    {
        qFatal("Failed to compile cubemaps reflect shader");
    }
    if (!m_reflectProgram->link())
        qFatal("Failed to link cubemaps reflect shader");

    // ---- 天空盒顶点（只需位置，36 个顶点，6 个面）----
    float skyboxVertices[] = {
        -1.0f,  1.0f, -1.0f,
        -1.0f, -1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f,  1.0f, -1.0f,
        -1.0f,  1.0f, -1.0f,

        -1.0f, -1.0f,  1.0f,
        -1.0f, -1.0f, -1.0f,
        -1.0f,  1.0f, -1.0f,
        -1.0f,  1.0f, -1.0f,
        -1.0f,  1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,

         1.0f, -1.0f, -1.0f,
         1.0f, -1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f,  1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,

        -1.0f, -1.0f,  1.0f,
        -1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f, -1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,

        -1.0f,  1.0f, -1.0f,
         1.0f,  1.0f, -1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
        -1.0f,  1.0f,  1.0f,
        -1.0f,  1.0f, -1.0f,

        -1.0f, -1.0f, -1.0f,
        -1.0f, -1.0f,  1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
        -1.0f, -1.0f,  1.0f,
         1.0f, -1.0f,  1.0f,
    };

    glGenVertexArrays(1, &m_skyboxVAO);
    glGenBuffers(1, &m_skyboxVBO);
    glBindVertexArray(m_skyboxVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_skyboxVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(skyboxVertices), skyboxVertices,
                 GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    // ---- 立方体贴图 ----
    m_cubemapTexture = loadCubemap({
        "textures/skybox/right.jpg",   // +X
        "textures/skybox/left.jpg",    // -X
        "textures/skybox/top.jpg",     // +Y
        "textures/skybox/bottom.jpg",  // -Y
        "textures/skybox/front.jpg",   // +Z
        "textures/skybox/back.jpg"     // -Z
    });

    m_skyboxProgram->bind();
    m_skyboxProgram->setUniformValue("skybox", 0);
    m_skyboxProgram->release();

    // ---- 木箱立方体（位置 + uv，共 36 个顶点）----
    float cubeVertices[] = {
        // Back face
        -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
         0.5f, -0.5f, -0.5f,  1.0f, 0.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,
        // Front face
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 1.0f,
        -0.5f,  0.5f,  0.5f,  0.0f, 1.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
        // Left face
        -0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
        -0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
        -0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
        // Right face
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
         0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
         0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
         0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
        // Bottom face
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
         0.5f, -0.5f, -0.5f,  1.0f, 1.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
         0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
        // Top face
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
         0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
         0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
        -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,
        -0.5f,  0.5f,  0.5f,  0.0f, 0.0f,
    };

    m_cubeTexture = loadTexture("textures/container.jpg");

    glGenVertexArrays(1, &m_cubeVAO);
    glGenBuffers(1, &m_cubeVBO);
    glBindVertexArray(m_cubeVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_cubeVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVertices), cubeVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                          (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);

    m_cubeProgram->bind();
    m_cubeProgram->setUniformValue("container", 0);
    m_cubeProgram->release();

    // ---- 反射/折射立方体（位置 + 法线，同一位置同一大小）----
    float reflectVertices[] = {
        // positions          // normals
        // Back face
        -0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
         0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
         0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
         0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
        -0.5f,  0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
        -0.5f, -0.5f, -0.5f,  0.0f,  0.0f, -1.0f,
        // Front face
        -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
         0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
        -0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
        -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f,
        // Left face
        -0.5f,  0.5f,  0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f,  0.5f, -0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f, -0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f, -0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f, -0.5f,  0.5f, -1.0f,  0.0f,  0.0f,
        -0.5f,  0.5f,  0.5f, -1.0f,  0.0f,  0.0f,
        // Right face
         0.5f,  0.5f,  0.5f,  1.0f,  0.0f,  0.0f,
         0.5f,  0.5f, -0.5f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  1.0f,  0.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  1.0f,  0.0f,  0.0f,
        // Bottom face
        -0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,
         0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,
        -0.5f, -0.5f,  0.5f,  0.0f, -1.0f,  0.0f,
        -0.5f, -0.5f, -0.5f,  0.0f, -1.0f,  0.0f,
        // Top face
        -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,
         0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,
        -0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f,
        -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f,
    };

    glGenVertexArrays(1, &m_reflectVAO);
    glGenBuffers(1, &m_reflectVBO);
    glBindVertexArray(m_reflectVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_reflectVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(reflectVertices), reflectVertices,
                 GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    m_reflectProgram->bind();
    m_reflectProgram->setUniformValue("skybox", 0);
    m_reflectProgram->release();

    // ---- 反射贴图着色器（章节习题：贴图 + 反射强度图混合）----
    if (!m_refmapProgram->addShaderFromSourceFile(QOpenGLShader::Vertex,
                                    "shaders/cubemaps/cubemaps_refmap.vert") ||
        !m_refmapProgram->addShaderFromSourceFile(QOpenGLShader::Fragment,
                                    "shaders/cubemaps/cubemaps_refmap.frag"))
    {
        qFatal("Failed to compile cubemaps refmap shader");
    }
    if (!m_refmapProgram->link())
        qFatal("Failed to link cubemaps refmap shader");
    m_refmapProgram->bind();
    // 天空盒绑在第 4 个纹理单元：0~3 已被 Mesh::Draw 的
    // diffuse/specular/normal/reflection 贴图占用（习题提示③）
    m_refmapProgram->setUniformValue("skybox", 4);
    m_refmapProgram->release();

    // ---- 模型加载（必须在 context 创建后，内部会生成纹理）----
    // 第三参数 mirrorImage：是否对贴图图像做垂直翻转（与 TextureFromFile 同义）
    m_backpack = std::make_unique<Model>("objects/backpack/backpack.obj", false, true);
    if (m_backpack->meshes.empty())
        qWarning() << "Failed to load backpack model";
    else
        fitModelToHeight(m_backpack, 1.5f, m_backpackScale, m_backpackYOffset);

    m_nanosuit = std::make_unique<Model>("objects/nanosuit/nanosuit.obj", false, false);
    if (m_nanosuit->meshes.empty())
        qWarning() << "Failed to load nanosuit model";
    else
        fitModelToHeight(m_nanosuit, 1.5f, m_nanosuitScale, m_nanosuitYOffset);
}

// ============================================================================
// paintGL — 课程第一个例子：先渲染天空盒，关闭深度写入
// ============================================================================

void GLCubemaps::paintGL()
{
    GLint defaultViewport[4];
    glGetIntegerv(GL_VIEWPORT, defaultViewport);
    const float aspect = static_cast<float>(defaultViewport[2]) / defaultViewport[3];

    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    const QMatrix4x4 projection = m_camera->getProjectionMatrix(aspect);
    const QMatrix4x4 view = m_camera->getViewMatrix();

    if (!m_renderLast) {
        // 课程原始做法：先渲染天空盒（关闭深度写入），再渲染物体
        drawSkybox(projection, view);
        drawCubes(projection, view);
    } else {
        // 优化版：先画不透明物体留下深度，最后画天空盒，
        // 靠 early-z 深度测试剔除被物体挡住的天空盒像素
        drawCubes(projection, view);
        glDepthFunc(GL_LEQUAL);   // 天空盒深度恒为 1.0 = 清除值，LEQUAL 才能通过
        drawSkybox(projection, view);
        glDepthFunc(GL_LESS);     // 还原默认
    }
}

// ============================================================================
// 绘制天空盒
// ============================================================================

void GLCubemaps::drawSkybox(const QMatrix4x4 &projection, const QMatrix4x4 &view)
{
    glDepthMask(GL_FALSE);
    m_skyboxProgram->bind();
    m_skyboxProgram->setUniformValue("projection", projection);
    m_skyboxProgram->setUniformValue("view", view);
    m_skyboxProgram->setUniformValue("fixToCamera", m_fixSkybox ? 1 : 0);
    m_skyboxProgram->setUniformValue("renderLast", m_renderLast ? 1 : 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemapTexture);
    glBindVertexArray(m_skyboxVAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);
    m_skyboxProgram->release();
    glDepthMask(GL_TRUE);
}

// ============================================================================
// 绘制场景物体（天空盒正中央 = 世界原点）
//   m_cubeMode: 0 = Texture 贴图渲染（立方体用 container.jpg，模型用自带 diffuse.jpg）
//               1 = Reflection 环境反射（铬金属）
//               2 = Refraction 环境折射（玻璃）
//               3 = Reflection Map 反射贴图混合（习题：仅模型，立方体回退为纯反射）
//   m_geoMode:  0 = Cube, 1 = Backpack, 2 = Nanosuit
// ============================================================================

void GLCubemaps::drawCubes(const QMatrix4x4 &projection, const QMatrix4x4 &view)
{
    // 几何体的 model 矩阵：模型按包围盒自动缩放并居中
    QMatrix4x4 model;
    if (m_geoMode == 1) {
        model.translate(0.0f, m_backpackYOffset, 0.0f);
        model.scale(m_backpackScale);
    } else if (m_geoMode == 2) {
        model.translate(0.0f, m_nanosuitYOffset, 0.0f);
        model.scale(m_nanosuitScale);
    }

    Model *currentModel = (m_geoMode == 1) ? m_backpack.get()
                        : (m_geoMode == 2) ? m_nanosuit.get() : nullptr;

    if (m_cubeMode == 0)
    {
        // ---- Texture：立方体用木箱贴图，模型用自带 diffuse 贴图 ----
        m_cubeProgram->bind();
        m_cubeProgram->setUniformValue("projection", projection);
        m_cubeProgram->setUniformValue("view", view);
        m_cubeProgram->setUniformValue("model", model);
        m_cubeProgram->setUniformValue("container", 0);
        // 模型贴图方向可能因资产约定不同而颠倒，立方体的 container 永远不翻
        glActiveTexture(GL_TEXTURE0);

        if (currentModel)
        {
            // Mesh::Draw 会把模型自带的 diffuse 贴图绑到 0 号单元，
            // 着色器采样 0 号单元即可拿到模型自己的贴图
            currentModel->Draw(*m_cubeProgram);
        }
        else
        {
            glBindTexture(GL_TEXTURE_2D, m_cubeTexture);
            glBindVertexArray(m_cubeVAO);
            glDrawArrays(GL_TRIANGLES, 0, 36);
            glBindVertexArray(0);
        }
        m_cubeProgram->release();
    }
    else if (m_cubeMode == 3 && currentModel)
    {
        // ---- Reflection Map（习题）：自身贴图与反射按强度图混合 ----
        m_refmapProgram->bind();
        m_refmapProgram->setUniformValue("projection", projection);
        m_refmapProgram->setUniformValue("view", view);
        m_refmapProgram->setUniformValue("model", model);
        m_refmapProgram->setUniformValue("viewPos", m_camera->getPosition());

        // 天空盒绑在第 4 个纹理单元（0~3 被 Mesh::Draw 的贴图占用）
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemapTexture);
        glActiveTexture(GL_TEXTURE0);

        currentModel->Draw(*m_refmapProgram);
        m_refmapProgram->release();
    }
    else
    {
        // ---- Reflection / Refraction：采样天空盒 ----
        // （Reflection Map 选了立方体时也回退到纯反射）
        m_reflectProgram->bind();
        m_reflectProgram->setUniformValue("projection", projection);
        m_reflectProgram->setUniformValue("view", view);
        m_reflectProgram->setUniformValue("model", model);
        m_reflectProgram->setUniformValue("viewPos", m_camera->getPosition());
        m_reflectProgram->setUniformValue("mode", m_cubeMode == 2 ? 1 : 0);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemapTexture);

        if (currentModel)
        {
            // 法线朝向各异的复杂曲面：反射随视角流动，折射像整块玻璃
            currentModel->Draw(*m_reflectProgram);
        }
        else
        {
            glBindVertexArray(m_reflectVAO);
            glDrawArrays(GL_TRIANGLES, 0, 36);
            glBindVertexArray(0);
        }
        m_reflectProgram->release();
    }
}
