#version 330 core

layout(location = 0) in vec3 aPos;

out vec3 TexCoords;

uniform mat4 projection;
uniform mat4 view;
uniform int fixToCamera;   // 1 = 去掉 view 平移，天空盒固定在相机上
uniform int renderLast;    // 1 = 优化版：最后渲染 + z=w 深度技巧

void main()
{
    // 立方体顶点位置直接作为采样立方体贴图的方向向量
    TexCoords = aPos;

    // ============================================================
    // 课程中出现的第一个问题：
    //   直接使用带平移的 view 矩阵，玩家移动（WASD）时天空盒
    //   也跟着一起移动，永远无法"走进"环境。
    //
    //   教程的解决方案：丢弃 view 的平移分量，只保留旋转
    //   （mat4(mat3(view))），让天空盒永远以摄像机为中心。
    // ============================================================
    vec4 pos;
    if (fixToCamera == 1)
        pos = projection * mat4(mat3(view)) * vec4(aPos, 1.0);   // 修复后
    else
        pos = projection * view * vec4(aPos, 1.0);               // 问题①原始版本

    // 优化版的深度技巧：pos.xyww 令 z = w，透视除法后 z/w = 1.0，
    // 深度恒为最大值——配合"最后渲染 + GL_LEQUAL"，被物体挡住的
    // 天空盒像素在深度测试阶段就被剔除，不进片段着色器
    gl_Position = (renderLast == 1) ? pos.xyww : pos;
}
