#version 330 core
out vec4 FragColor;

in vec2 TexCoords;
in vec3 FragPos;
in vec3 Normal;

uniform sampler2D texture_diffuse1;
uniform sampler2D texture_specular1;

uniform vec3 lightPos;
uniform vec3 viewPos;
uniform vec3 lightColor;

uniform bool uEnableSpecular;   // 是否叠加镜面高光（Specular 选项）
uniform bool uUseSpecularMap;   // 模型是否带 specular 贴图
uniform float uShininess;       // 反光度
uniform float uSpecularStrength;

void main()
{
    vec3 albedo = texture(texture_diffuse1, TexCoords).rgb;
    vec3 norm = normalize(Normal);
    vec3 lightDir = normalize(lightPos - FragPos);
    vec3 viewDir = normalize(viewPos - FragPos);

    // ambient
    vec3 ambient = 0.15 * lightColor;

    // diffuse
    float diff = max(dot(norm, lightDir), 0.0);
    vec3 diffuse = diff * lightColor;

    // specular（Specular 选项关闭时为 0，只保留环境光 + 漫反射）
    vec3 specular = vec3(0.0);
    if (uEnableSpecular)
    {
        vec3 reflectDir = reflect(-lightDir, norm);
        float spec = pow(max(dot(viewDir, reflectDir), 0.0), uShininess);
        // specular 贴图多为单通道灰度图（上传为 GL_RED），
        // 采样后只有 r 有值，必须用 .r 展开，否则高光会只剩红色
        vec3 specMask = uUseSpecularMap
                      ? vec3(texture(texture_specular1, TexCoords).r)
                      : vec3(0.5);
        specular = uSpecularStrength * spec * specMask * lightColor;
    }

    vec3 result = (ambient + diffuse) * albedo + specular;
    FragColor = vec4(result, 1.0);
}
