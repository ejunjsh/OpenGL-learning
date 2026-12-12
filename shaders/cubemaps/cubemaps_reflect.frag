#version 330 core

in vec3 FragPos;
in vec3 Normal;

out vec4 FragColor;

uniform vec3 viewPos;
uniform samplerCube skybox;
uniform int mode;   // 0 = 反射 reflect, 1 = 折射 refract

void main()
{
    // 入射方向：摄像机指向片元
    vec3 I = normalize(FragPos - viewPos);
    vec3 R;

    if (mode == 1)
    {
        // 斯涅尔定律：eta = 入射介质折射率 / 折射介质折射率
        // 空气(1.00) → 玻璃(1.52)
        const float ratio = 1.00 / 1.52;
        R = refract(I, normalize(Normal), ratio);
    }
    else
    {
        R = reflect(I, normalize(Normal));
    }

    FragColor = vec4(texture(skybox, R).rgb, 1.0);
}
