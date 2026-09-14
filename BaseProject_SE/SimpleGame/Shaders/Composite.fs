#version 120
uniform sampler2D scene;
uniform sampler2D blurred;
uniform sampler2D bloom;
uniform float exposure;
uniform float bloomStrength;
uniform float vignetteStrength;
uniform float edgeBlurStrength;
varying vec2 uv;
vec3 tonemap(vec3 x) {
    return clamp((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14),0.0,1.0);
}
void main() {
    // Elliptical mask in normalized screen coordinates, stable across resolutions.
    float radius=length((uv-0.5)*2.0);
    float edge=smoothstep(0.48,1.20,radius);
    vec3 c=mix(texture2D(scene,uv).rgb,texture2D(blurred,uv).rgb,edge*edgeBlurStrength);
    c+=texture2D(bloom,uv).rgb*bloomStrength;
    c*=1.0-vignetteStrength*smoothstep(0.35,1.3,radius);
    gl_FragColor=vec4(pow(tonemap(c*exposure),vec3(1.0/2.2)),1.0);
}
