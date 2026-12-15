#version 330 core
out vec4 FragColor;

in vec3 vColor;

void main()
{
    // 把方形点精灵裁成圆形
    vec2 coord = gl_PointCoord - vec2(0.5);
    if (dot(coord, coord) > 0.25)
        discard;

    FragColor = vec4(vColor, 1.0);
}
