#pragma once

#include "glcamerabase.h"

class GLGeometryShader : public GLCameraBase
{
    Q_OBJECT
public:
    explicit GLGeometryShader(QWidget *parent = nullptr);
    ~GLGeometryShader() override;

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
};
