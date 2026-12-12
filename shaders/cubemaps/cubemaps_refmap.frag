#version 330 core

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoords;

out vec4 FragColor;

uniform vec3 viewPos;
uniform samplerCube skybox;             // 绑定在第 4 个纹理单元（GL_TEXTURE4）
uniform sampler2D texture_diffuse1;  // 模型自身漫反射贴图（Mesh::Draw 自动绑定）
// 反射强度图：借道 AMBIENT 通道加载，model.h 中它的类型名仍叫 texture_height，
// Mesh::Draw 按类型名拼 uniform，所以这里必须叫 texture_height1
uniform sampler2D texture_height1;

void main()
{
    // 反射方向：入射向量关于法线镜像
    vec3 I = normalize(FragPos - viewPos);
    vec3 R = reflect(I, normalize(Normal));
    vec3 reflColor = texture(skybox, R).rgb;

    // 自身底色
    vec3 baseColor = texture(texture_diffuse1, TexCoords).rgb;

    // 反射强度图：白 = 全金属（全反射），黑 = 布料（无反射）
    float reflStrength = texture(texture_height1, TexCoords).r;

    FragColor = vec4(mix(baseColor, reflColor, reflStrength), 1.0);
}
