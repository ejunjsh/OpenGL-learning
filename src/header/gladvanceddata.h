#pragma once

#include "glcamerabase.h"
#include <QOpenGLShaderProgram>
#include <vector>

class QCheckBox;

class GLAdvancedData : public GLCameraBase
{
    Q_OBJECT
public:
    explicit GLAdvancedData(QWidget *parent = nullptr);
    ~GLAdvancedData() override;

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    void setupMenu();
    void setupGrid();
    void updatePositions(float t);
    void updateColorBand(float t);

    QOpenGLShaderProgram m_program;

    GLuint m_vao = 0;
    GLuint m_vbo = 0;

    int m_gridSize = 64;
    int m_pointCount = 0;
    int m_posBytes = 0;
    int m_colorBytes = 0;

    std::vector<float> m_positions;  // 保留 x/z，用于波浪公式和恢复颜色行
    std::vector<float> m_baseColors; // 初始颜色，用于恢复亮带经过的行
    int m_bandRow = -1;

    QCheckBox *m_mapToggle = nullptr;
    bool m_useMapBuffer = true;
    QCheckBox *m_bandToggle = nullptr;
    bool m_showBand = true;
};
