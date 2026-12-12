#include "header/glmodelloading.h"
#include <QMatrix4x4>
#include <QVBoxLayout>
#include <QLabel>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QtMath>
#include <limits>

// 计算模型的包围盒中心、外接球半径和高度，用于归一化缩放与光源轨道
static void computeModelBounds(const Model &model, QVector3D &outCenter,
                               float &outRadius, float &outHeight)
{
    float minX = std::numeric_limits<float>::max(), maxX = std::numeric_limits<float>::lowest();
    float minY = std::numeric_limits<float>::max(), maxY = std::numeric_limits<float>::lowest();
    float minZ = std::numeric_limits<float>::max(), maxZ = std::numeric_limits<float>::lowest();
    for (const Mesh &mesh : model.meshes)
        for (const Vertex &v : mesh.vertices)
        {
            minX = qMin(minX, v.Position.x()); maxX = qMax(maxX, v.Position.x());
            minY = qMin(minY, v.Position.y()); maxY = qMax(maxY, v.Position.y());
            minZ = qMin(minZ, v.Position.z()); maxZ = qMax(maxZ, v.Position.z());
        }
    outCenter = QVector3D((minX + maxX) * 0.5f, (minY + maxY) * 0.5f, (minZ + maxZ) * 0.5f);
    const QVector3D extent(maxX - minX, maxY - minY, maxZ - minZ);
    outRadius = qMax(0.5f, extent.length() * 0.5f);
    outHeight = extent.y();
}

GLModelLoading::GLModelLoading(QWidget *parent)
    : GLCameraBase(parent)
{
    setName("GLModelLoading");
    setupMenu();
}

GLModelLoading::~GLModelLoading()
{
    makeCurrent();
    if (m_lightVAO) glDeleteVertexArrays(1, &m_lightVAO);
    if (m_lightVBO) glDeleteBuffers(1, &m_lightVBO);
    m_model.reset();
    doneCurrent();
}

void GLModelLoading::setupMenu()
{
    QFrame *menu = getMenuPanel();
    QVBoxLayout *menuLayout = new QVBoxLayout(menu);

    QLabel *authorLabel = new QLabel("Author Enhanced", menu);
    authorLabel->setStyleSheet("color: white; font-weight: bold; margin-top: 8px;");

    m_modelSelector = new QComboBox(menu);
    m_modelSelector->setStyleSheet(
        "QComboBox { color: white; background: #3a3a3a; border: 1px solid #555; "
        "padding: 4px 8px; border-radius: 4px; }"
        "QComboBox QAbstractItemView { color: white; background: #2b2b2b; "
        "selection-background-color: #555; }"
        "QComboBox::drop-down { border: none; }");

    // Scan objects/ directory for model files
    QDir objDir("objects");
    const QStringList filters = {"*.obj", "*.dae", "*.gltf", "*.fbx"};
    QFileInfoList entries = objDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &dir : entries)
    {
        for (const QString &filter : filters)
        {
            QFileInfoList models = QDir(dir.absoluteFilePath()).entryInfoList({filter});
            for (const QFileInfo &modelFile : models)
            {
                QString displayName = dir.fileName() + " (" + modelFile.suffix().toUpper() + ")";
                m_modelSelector->addItem(displayName);
                m_modelPaths.append(modelFile.filePath());
            }
        }
    }

    QCheckBox *specularToggle = new QCheckBox("Specular", menu);
    specularToggle->setStyleSheet("color: white;");
    m_specularToggle = specularToggle;

    menuLayout->addWidget(authorLabel);
    menuLayout->addWidget(m_modelSelector);
    menuLayout->addWidget(specularToggle);
    menuLayout->addStretch();

    connect(specularToggle, &QCheckBox::toggled, this, [this](bool checked) {
        m_useSpecular = checked;
    });

    connect(m_modelSelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &GLModelLoading::onModelSelected);
}

void GLModelLoading::onModelSelected(int index)
{
    if (index < 0 || index >= m_modelPaths.size())
        return;
    makeCurrent();
    loadModelFile(m_modelPaths[index]);
    doneCurrent();
}

void GLModelLoading::loadModelFile(const QString &filePath)
{
    m_model.reset();

    // objects/ 下各资产的贴图 V 方向约定不同：
    // backpack 与默认管线一致；其余模型（nanosuit 等）需要额外翻转一次
    const bool isBackpack = filePath.contains(QStringLiteral("backpack"),
                                              Qt::CaseInsensitive);
    const bool mirrorImage = isBackpack;

    m_model = std::make_unique<Model>(filePath.toStdString(), false, mirrorImage);

    // 该模型是否带 specular 贴图（有则用贴图控制高光强度，没有则用常数）
    m_modelHasSpecularMap = false;
    for (const Mesh &mesh : m_model->meshes)
        for (const Texture &tex : mesh.textures)
            if (tex.type == "texture_specular")
                m_modelHasSpecularMap = true;

    // 原始资产单位各不相同（nanosuit 高 15.4、rock 高 1.7），
    // 这里按包围盒统一缩放到目标高度并居中，避免切换时忽大忽小
    QVector3D rawCenter;
    float rawRadius = 1.0f;
    float rawHeight = 1.0f;
    computeModelBounds(*m_model, rawCenter, rawRadius, rawHeight);

    const float targetHeight = 2.0f;
    m_modelScale = (rawHeight > 0.0f) ? targetHeight / rawHeight : 1.0f;
    m_modelOffset = -rawCenter * m_modelScale;
    m_orbitRadius = qMax(1.2f, rawRadius * m_modelScale * 1.6f);
}

void GLModelLoading::initializeGL()
{
    GLBase::initializeGL();

    // 带光照的着色器：默认 ambient + diffuse，Specular 选项叠加高光
    if (!m_litProgram.addShaderFromSourceFile(QOpenGLShader::Vertex, "shaders/model_loading/model_loading.vert") ||
        !m_litProgram.addShaderFromSourceFile(QOpenGLShader::Fragment, "shaders/model_loading/model_loading.frag"))
    {
        qFatal("Failed to compile lit shader");
    }
    if (!m_litProgram.link())
        qFatal("Failed to link lit shader");

    // 发光光源立方体（复用 color 章的着色器）
    if (!m_lightProgram.addShaderFromSourceFile(QOpenGLShader::Vertex, "shaders/color/light_cube.vert") ||
        !m_lightProgram.addShaderFromSourceFile(QOpenGLShader::Fragment, "shaders/color/light_cube.frag"))
    {
        qFatal("Failed to compile light cube shader");
    }
    if (!m_lightProgram.link())
        qFatal("Failed to link light cube shader");

    // 光源立方体顶点（仅位置，36 个顶点 / 12 个三角形）
    float lightVertices[] = {
        -0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,
         0.5f,  0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f, -0.5f, -0.5f,
        -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f,  0.5f,  0.5f,
         0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f, -0.5f, -0.5f,  0.5f,
        -0.5f,  0.5f,  0.5f, -0.5f,  0.5f, -0.5f, -0.5f, -0.5f, -0.5f,
        -0.5f, -0.5f, -0.5f, -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,  0.5f,
         0.5f,  0.5f,  0.5f,  0.5f,  0.5f, -0.5f,  0.5f, -0.5f, -0.5f,
         0.5f, -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,  0.5f,  0.5f,  0.5f,
        -0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,
         0.5f, -0.5f,  0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f, -0.5f,
        -0.5f,  0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f,  0.5f,
         0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f, -0.5f,
    };

    glGenVertexArrays(1, &m_lightVAO);
    glGenBuffers(1, &m_lightVBO);
    glBindVertexArray(m_lightVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_lightVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(lightVertices), lightVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    // Load first model (or default if dropdown not yet populated)
    if (!m_modelPaths.isEmpty())
    {
        loadModelFile(m_modelPaths.first());
    }
}

void GLModelLoading::paintGL()
{
    glClearColor(0.05f, 0.05f, 0.05f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    if (!m_model)
        return;

    const float aspect = static_cast<float>(width()) / height();
    const QMatrix4x4 projection = m_camera->getProjectionMatrix(aspect);
    const QMatrix4x4 view = m_camera->getViewMatrix();
    const QVector3D viewPos = m_camera->getPosition();

    // 光源随时间绕模型（已居中到原点）做圆周运动
    const float t = elapsedTime();
    const QVector3D lightPos(
        qCos(t) * m_orbitRadius,
        qSin(t * 0.6f) * m_orbitRadius * 0.35f,
        qSin(t) * m_orbitRadius
    );

    // Model matrix — 归一化：先把包围盒中心移到原点，再统一缩放到目标高度
    QMatrix4x4 model;
    model.translate(m_modelOffset);
    model.scale(m_modelScale);

    // 始终用光照着色器：默认有环境光 + 漫反射，Specular 勾选时额外叠加高光
    m_litProgram.bind();
    m_litProgram.setUniformValue("projection", projection);
    m_litProgram.setUniformValue("view", view);
    m_litProgram.setUniformValue("model", model);
    m_litProgram.setUniformValue("lightPos", lightPos);
    m_litProgram.setUniformValue("viewPos", viewPos);
    m_litProgram.setUniformValue("lightColor", QVector3D(1.0f, 1.0f, 1.0f));
    m_litProgram.setUniformValue("uEnableSpecular", m_useSpecular);
    m_litProgram.setUniformValue("uUseSpecularMap", m_modelHasSpecularMap);
    m_litProgram.setUniformValue("uShininess", 32.0f);
    m_litProgram.setUniformValue("uSpecularStrength", 1.0f);

    m_model->Draw(m_litProgram);

    // 发光的小立方体标记光源位置（不受光照影响，始终白色）
    drawLightCube(projection, view, lightPos, qMax(0.08f, m_orbitRadius * 0.05f));
}

void GLModelLoading::drawLightCube(const QMatrix4x4 &projection, const QMatrix4x4 &view,
                                   const QVector3D &lightPos, float lightScale)
{
    m_lightProgram.bind();
    m_lightProgram.setUniformValue("projection", projection);
    m_lightProgram.setUniformValue("view", view);

    QMatrix4x4 lightModel;
    lightModel.translate(lightPos);
    lightModel.scale(lightScale);
    m_lightProgram.setUniformValue("model", lightModel);

    glBindVertexArray(m_lightVAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);
    m_lightProgram.release();
}
