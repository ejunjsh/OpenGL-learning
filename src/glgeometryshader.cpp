#include "header/glgeometryshader.h"

GLGeometryShader::GLGeometryShader(QWidget *parent)
    : GLCameraBase(parent)
{
    setName("Geometry Shader");
}

GLGeometryShader::~GLGeometryShader()
{
    makeCurrent();
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    doneCurrent();
}

void GLGeometryShader::initializeGL()
{
    GLBase::initializeGL();

    if (!m_program.addShaderFromSourceFile(QOpenGLShader::Vertex,
                                           "shaders/geometry_shader/geometry_shader.vert") ||
        !m_program.addShaderFromSourceFile(QOpenGLShader::Geometry,
                                           "shaders/geometry_shader/geometry_shader.geom") ||
        !m_program.addShaderFromSourceFile(QOpenGLShader::Fragment,
                                           "shaders/geometry_shader/geometry_shader.frag"))
    {
        qFatal("Failed to compile geometry shader");
    }
    if (!m_program.link())
        qFatal("Failed to link geometry shader program");

    // NDC 平面上的 4 个点，由几何着色器把每个点扩展成一条水平线
    float points[] = {
        -0.5f,  0.5f, // top-left
         0.5f,  0.5f, // top-right
         0.5f, -0.5f, // bottom-right
        -0.5f, -0.5f  // bottom-left
    };

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(points), points, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLGeometryShader::paintGL()
{
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    m_program.bind();
    glBindVertexArray(m_vao);
    glDrawArrays(GL_POINTS, 0, 4);
    glBindVertexArray(0);
    m_program.release();
}
