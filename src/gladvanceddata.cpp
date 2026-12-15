#include "header/gladvanceddata.h"
#include <QCheckBox>
#include <QVBoxLayout>
#include <QVector3D>
#include <cmath>
#include <cstdint>

GLAdvancedData::GLAdvancedData(QWidget *parent)
    : GLCameraBase(parent)
{
    setName("GLAdvancedData");
    setupMenu();
}

GLAdvancedData::~GLAdvancedData()
{
    makeCurrent();
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    doneCurrent();
}

void GLAdvancedData::setupMenu()
{
    QFrame *menu = getMenuPanel();
    QVBoxLayout *menuLayout = new QVBoxLayout(menu);

    m_mapToggle = new QCheckBox("Use glMapBuffer", menu);
    m_mapToggle->setStyleSheet("color: white;");
    m_mapToggle->setChecked(m_useMapBuffer);

    m_bandToggle = new QCheckBox("Show Color Band", menu);
    m_bandToggle->setStyleSheet("color: white;");
    m_bandToggle->setChecked(m_showBand);

    menuLayout->addWidget(m_mapToggle);
    menuLayout->addWidget(m_bandToggle);
    menuLayout->addStretch();

    connect(m_mapToggle, &QCheckBox::toggled, this, [this](bool checked) {
        m_useMapBuffer = checked;
    });
    connect(m_bandToggle, &QCheckBox::toggled, this, [this](bool checked) {
        m_showBand = checked;
    });
}

void GLAdvancedData::initializeGL()
{
    GLBase::initializeGL();

    if (!m_program.addShaderFromSourceFile(QOpenGLShader::Vertex, "shaders/advanced_data/points.vert") ||
        !m_program.addShaderFromSourceFile(QOpenGLShader::Fragment, "shaders/advanced_data/points.frag"))
    {
        qFatal("Failed to compile advanced data shaders");
    }
    if (!m_program.link())
        qFatal("Failed to link advanced data shader program");

    // 稍微抬高相机并俯视点阵
    m_camera->setPosition(QVector3D(0.0f, 3.0f, 5.5f));
    m_camera->setPitch(-25.0f);

    setupGrid();
}

void GLAdvancedData::setupGrid()
{
    m_gridSize = 64;
    m_pointCount = m_gridSize * m_gridSize;
    m_posBytes = m_pointCount * 3 * static_cast<int>(sizeof(float));
    m_colorBytes = m_posBytes;

    m_positions.resize(m_pointCount * 3);
    m_baseColors.resize(m_pointCount * 3);

    for (int z = 0; z < m_gridSize; ++z)
    {
        for (int x = 0; x < m_gridSize; ++x)
        {
            const int i = (z * m_gridSize + x) * 3;
            const float u = static_cast<float>(x) / (m_gridSize - 1);
            const float v = static_cast<float>(z) / (m_gridSize - 1);

            // 位置块：x/z 铺在 [-2, 2]，y 每帧由波浪公式更新
            m_positions[i]     = (u - 0.5f) * 4.0f;
            m_positions[i + 1] = 0.0f;
            m_positions[i + 2] = (v - 0.5f) * 4.0f;

            // 颜色块：蓝青渐变，亮带会临时覆盖其中一行
            m_baseColors[i]     = 0.15f + 0.35f * u;
            m_baseColors[i + 1] = 0.45f + 0.35f * v;
            m_baseColors[i + 2] = 0.85f;
        }
    }

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);

    // Advanced Data: 先只分配内存，再分块填充
    glBufferData(GL_ARRAY_BUFFER, m_posBytes + m_colorBytes, nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, m_posBytes, m_positions.data());
    glBufferSubData(GL_ARRAY_BUFFER, m_posBytes, m_colorBytes, m_baseColors.data());

    // 两个属性分块存储：各自紧密排列，stride = 0
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<void*>(static_cast<uintptr_t>(m_posBytes)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLAdvancedData::updatePositions(float t)
{
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);

    if (m_useMapBuffer)
    {
        // 方式一：映射 GPU 内存，直接写 position 块
        float *ptr = static_cast<float*>(glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY));
        if (ptr)
        {
            for (int i = 0; i < m_pointCount; ++i)
            {
                const float x = m_positions[i * 3];
                const float z = m_positions[i * 3 + 2];
                ptr[i * 3 + 1] = std::sin(x * 1.5f + t * 1.6f) *
                                 std::cos(z * 1.5f + t * 1.1f) * 0.35f;
            }
            glUnmapBuffer(GL_ARRAY_BUFFER);
        }
    }
    else
    {
        // 方式二：CPU 侧算好，再用 glBufferSubData 局部更新 position 块
        for (int i = 0; i < m_pointCount; ++i)
        {
            const float x = m_positions[i * 3];
            const float z = m_positions[i * 3 + 2];
            m_positions[i * 3 + 1] = std::sin(x * 1.5f + t * 1.6f) *
                                     std::cos(z * 1.5f + t * 1.1f) * 0.35f;
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, m_posBytes, m_positions.data());
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLAdvancedData::updateColorBand(float t)
{
    if (!m_showBand && m_bandRow < 0)
        return;

    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);

    // 先把上一行恢复成基础色——只更新一行的数据
    if (m_bandRow >= 0)
    {
        std::vector<float> row(m_gridSize * 3);
        for (int x = 0; x < m_gridSize; ++x)
        {
            const int src = (m_bandRow * m_gridSize + x) * 3;
            row[x * 3]     = m_baseColors[src];
            row[x * 3 + 1] = m_baseColors[src + 1];
            row[x * 3 + 2] = m_baseColors[src + 2];
        }
        glBufferSubData(GL_ARRAY_BUFFER,
                        m_posBytes + m_bandRow * m_gridSize * 3 * static_cast<int>(sizeof(float)),
                        static_cast<GLsizeiptr>(row.size() * sizeof(float)),
                        row.data());
        m_bandRow = -1;
    }

    // 再把当前行改成亮橙色——同样是局部更新
    if (m_showBand)
    {
        const int rowIndex = static_cast<int>(t * 6.0f) % m_gridSize;
        std::vector<float> row(m_gridSize * 3);
        for (int x = 0; x < m_gridSize; ++x)
        {
            row[x * 3]     = 1.0f;
            row[x * 3 + 1] = 0.45f;
            row[x * 3 + 2] = 0.10f;
        }
        glBufferSubData(GL_ARRAY_BUFFER,
                        m_posBytes + rowIndex * m_gridSize * 3 * static_cast<int>(sizeof(float)),
                        static_cast<GLsizeiptr>(row.size() * sizeof(float)),
                        row.data());
        m_bandRow = rowIndex;
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLAdvancedData::paintGL()
{
    glClearColor(0.04f, 0.05f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_PROGRAM_POINT_SIZE);

    const float t = elapsedTime();
    updatePositions(t);
    updateColorBand(t);

    const float aspect = static_cast<float>(width()) / height();

    m_program.bind();
    m_program.setUniformValue("projection", m_camera->getProjectionMatrix(aspect));
    m_program.setUniformValue("view", m_camera->getViewMatrix());
    m_program.setUniformValue("uPointSize", 5.0f);

    glBindVertexArray(m_vao);
    glDrawArrays(GL_POINTS, 0, m_pointCount);
    glBindVertexArray(0);

    m_program.release();
}
