#version 120
uniform sampler2D source;
uniform vec2 stepUV;
uniform int mode;
uniform float threshold;
varying vec2 uv;
vec3 sampleSource(vec2 location) {
    vec3 c=texture2D(source,location).rgb;
    if(mode==1) {
        // Soft knee avoids abrupt halos as a small flame flickers across the threshold.
        float peak=max(c.r,max(c.g,c.b));
        float knee=max(threshold*0.5,0.0001);
        float soft=clamp(peak-threshold+knee,0.0,2.0*knee);
        soft=soft*soft/(4.0*knee);
        c*=max(peak-threshold,soft)/max(peak,0.0001);
    }
    return c;
}
void main() {
    vec3 c;
    if(mode==0 || mode==1) {
        // Extract before averaging so narrow emissive cores survive downsampling.
        c=(sampleSource(uv+stepUV*vec2(-0.5,-0.5))
          +sampleSource(uv+stepUV*vec2(0.5,-0.5))
          +sampleSource(uv+stepUV*vec2(-0.5,0.5))
          +sampleSource(uv+stepUV*vec2(0.5,0.5)))*0.25;
    } else {
        c=texture2D(source,uv).rgb*0.227027;
        c+=(texture2D(source,uv+stepUV*1.384615).rgb+texture2D(source,uv-stepUV*1.384615).rgb)*0.316216;
        c+=(texture2D(source,uv+stepUV*3.230769).rgb+texture2D(source,uv-stepUV*3.230769).rgb)*0.070270;
    }
    gl_FragColor=vec4(c,1.0);
}
