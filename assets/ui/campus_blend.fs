#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;

uniform sampler2D texture0;
uniform sampler2D rightImage;
uniform vec4 view; // 視窗寬高比、縮放、左圖與右圖的水平焦點

// 每張圖覆蓋 60% 畫寬。焦點略往外側擺，避免主要建築被選單遮住。
const float panel = 0.60;
vec2 crop(sampler2D image, float focus, float center, float offset)
{
    vec2 pixels = vec2(textureSize(image, 0));
    float ratio = panel * view.x * pixels.y / pixels.x;
    vec2 span = min(vec2(1.0), vec2(ratio, 1.0 / ratio)) / view.y;
    vec2 start = clamp(vec2(focus, 0.5) - vec2(center, 0.5) * span,
                       vec2(0.0), 1.0 - span);
    vec2 local = vec2((fragTexCoord.x - offset) / panel, fragTexCoord.y);
    return start + span * local;
}

void main()
{
    vec3 left = texture(texture0, crop(texture0, view.z, 0.40, 0.0)).rgb;
    vec3 right = texture(rightImage, crop(rightImage, view.w, 0.60, 1.0 - panel)).rgb;
    float weight = smoothstep(1.0 - panel, panel, fragTexCoord.x);
    finalColor = vec4(mix(left, right, weight), fragColor.a);
}
