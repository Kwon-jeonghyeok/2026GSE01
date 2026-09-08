#include "stdafx.h"
#include "Renderer.h"
#include "Dependencies/freeglut.h"
#include <cmath>
#include <iostream>
#pragma comment(lib, "opengl32.lib")
namespace {
const char* SceneVS=R"GLSL(#version 120
void main() { gl_Position=ftransform(); }
)GLSL";
const char* SceneFS=R"GLSL(#version 120
uniform vec4 color;
void main() {
    // Palette colors are authored in display space; lighting/compositing is linear.
    gl_FragColor=vec4(pow(max(color.rgb,vec3(0.0)),vec3(2.2)),color.a);
}
)GLSL";
const char* QuadVS=R"GLSL(#version 120
varying vec2 uv;
void main() { gl_Position=gl_Vertex; uv=gl_MultiTexCoord0.xy; }
)GLSL";
const char* FilterFS=R"GLSL(#version 120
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
)GLSL";
const char* CompositeFS=R"GLSL(#version 120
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
)GLSL";
GLuint Shader(GLenum type,const char* source) {
    GLuint shader=glCreateShader(type); if(!shader) return 0;
    glShaderSource(shader,1,&source,nullptr); glCompileShader(shader);
    GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) { char log[2048]={}; glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        std::cerr<<"Post-process shader: "<<log<<'\n'; glDeleteShader(shader); return 0; }
    return shader;
}
GLuint Program(const char* vs,const char* fs) {
    GLuint v=Shader(GL_VERTEX_SHADER,vs),f=Shader(GL_FRAGMENT_SHADER,fs);
    if(!v || !f) { if(v) glDeleteShader(v); if(f) glDeleteShader(f); return 0; }
    GLuint p=glCreateProgram();
    if(p) { glAttachShader(p,v); glAttachShader(p,f); glLinkProgram(p); }
    glDeleteShader(v); glDeleteShader(f);
    if(!p) return 0;
    GLint ok=0; glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if(!ok) { char log[2048]={}; glGetProgramInfoLog(p,sizeof(log),nullptr,log);
        std::cerr<<"Post-process program: "<<log<<'\n'; glDeleteProgram(p); return 0; }
    return p;
}
float Clamp(float v,float lo,float hi) { return v<lo?lo:(v>hi?hi:v); }
}
Renderer::Renderer(int w,int h):width_(w>0?w:1),height_(h>0?h:1) {
    supported_=(GLEW_VERSION_3_0 || GLEW_ARB_framebuffer_object)
        && (GLEW_VERSION_3_0 || GLEW_ARB_texture_float);
    if(supported_) {
        sceneProgram_=Program(SceneVS,SceneFS); filterProgram_=Program(QuadVS,FilterFS);
        compositeProgram_=Program(QuadVS,CompositeFS);
        supported_=sceneProgram_ && filterProgram_ && compositeProgram_;
    }
    if(supported_) CreateTargets();
    if(!ready_) std::cerr<<"HDR unavailable: using original direct renderer.\n";
}
Renderer::~Renderer() {
    ReleaseTargets();
    if(sceneProgram_) glDeleteProgram(sceneProgram_);
    if(filterProgram_) glDeleteProgram(filterProgram_);
    if(compositeProgram_) glDeleteProgram(compositeProgram_);
}
void Renderer::ReleaseTargets() {
    // All resources must be released while the GLUT context is still alive.
    if(framebuffers_[0]) glDeleteFramebuffers(5,framebuffers_);
    if(textures_[0]) glDeleteTextures(5,textures_);
    for(int i=0;i<5;++i) { framebuffers_[i]=0; textures_[i]=0; }
    ready_=false;
}
void Renderer::CreateTargets() {
    ReleaseTargets(); if(!supported_) return;
    GLint limit=0; glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
    if(width_>limit || height_>limit) return;
    glGenFramebuffers(5,framebuffers_); glGenTextures(5,textures_);
    const int halfW=(width_+1)/2,halfH=(height_+1)/2;
    bool complete=true;
    for(int i=0;i<5;++i) {
        glBindTexture(GL_TEXTURE_2D,textures_[i]);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,i==0?width_:halfW,i==0?height_:halfH,0,GL_RGBA,GL_FLOAT,nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER,framebuffers_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures_[i],0);
        glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) complete=false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,0); glBindTexture(GL_TEXTURE_2D,0);
    glDrawBuffer(GL_BACK);
    if(!complete) { ReleaseTargets(); std::cerr<<"HDR framebuffer creation failed; using direct rendering.\n"; }
    else ready_=true;
}
void Renderer::Resize(int w,int h) {
    w=w>0?w:1; h=h>0?h:1;
    if(w==width_ && h==height_) return;
    width_=w; height_=h; CreateTargets();
}
void Renderer::Begin() {
    drawingScene_=ready_ && effects_.enabled;
    if(supported_) glBindFramebuffer(GL_FRAMEBUFFER,drawingScene_?framebuffers_[0]:0);
    glViewport(0,0,width_,height_);
    glActiveTexture(GL_TEXTURE0); glDisable(GL_TEXTURE_2D);
    if(GLEW_VERSION_3_0 || GLEW_ARB_framebuffer_sRGB || GLEW_EXT_framebuffer_sRGB) glDisable(GL_FRAMEBUFFER_SRGB);
    if(drawingScene_) glClearColor(std::pow(.055f,2.2f),std::pow(.075f,2.2f),std::pow(.087f,2.2f),1);
    else glClearColor(.055f,.075f,.087f,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(drawingScene_?sceneProgram_:0); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0,width_,height_,0,-1,1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}
void Renderer::SetColor(Color c) {
    if(drawingScene_) glUniform4f(glGetUniformLocation(sceneProgram_,"color"),c.r,c.g,c.b,c.a);
    else glColor4f(c.r,c.g,c.b,c.a);
}
void Renderer::ScreenQuad() {
    glBegin(GL_QUADS);
    glTexCoord2f(0,0); glVertex2f(-1,-1);
    glTexCoord2f(1,0); glVertex2f(1,-1);
    glTexCoord2f(1,1); glVertex2f(1,1);
    glTexCoord2f(0,1); glVertex2f(-1,1);
    glEnd();
}
void Renderer::Filter(GLuint source,int destination,float dx,float dy,int mode) {
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffers_[destination]);
    glViewport(0,0,(width_+1)/2,(height_+1)/2);
    glUseProgram(filterProgram_); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,source);
    glUniform1i(glGetUniformLocation(filterProgram_,"source"),0);
    glUniform2f(glGetUniformLocation(filterProgram_,"stepUV"),dx,dy);
    glUniform1i(glGetUniformLocation(filterProgram_,"mode"),mode);
    glUniform1f(glGetUniformLocation(filterProgram_,"threshold"),Clamp(effects_.bloomThreshold,0,20));
    ScreenQuad();
}
void Renderer::EndScene() {
    if(!drawingScene_) return;
    glDisable(GL_BLEND);
    const float dx=1.f/((width_+1)/2),dy=1.f/((height_+1)/2);
    Filter(textures_[0],1,1.f/width_,1.f/height_,0);
    Filter(textures_[1],2,dx*2,0,2);
    Filter(textures_[2],3,0,dy*2,2); // Preserve blurred scene for the edge mask.
    Filter(textures_[0],1,1.f/width_,1.f/height_,1);
    Filter(textures_[1],2,dx*3,0,2);
    Filter(textures_[2],4,0,dy*3,2); // Preserve bloom separately from scene blur.
    // A second separable pass smooths the glow without drawing translucent discs.
    Filter(textures_[4],1,dx*2,0,2);
    Filter(textures_[1],4,0,dy*2,2);
    glBindFramebuffer(GL_FRAMEBUFFER,0); glDrawBuffer(GL_BACK); glViewport(0,0,width_,height_);
    glUseProgram(compositeProgram_);
    const GLuint input[]={textures_[0],textures_[3],textures_[4]};
    const char* names[]={"scene","blurred","bloom"};
    for(int i=0;i<3;++i) { glActiveTexture(GL_TEXTURE0+i); glBindTexture(GL_TEXTURE_2D,input[i]);
        glUniform1i(glGetUniformLocation(compositeProgram_,names[i]),i); }
    glUniform1f(glGetUniformLocation(compositeProgram_,"exposure"),Clamp(effects_.exposure,.1f,5));
    glUniform1f(glGetUniformLocation(compositeProgram_,"bloomStrength"),Clamp(effects_.bloomStrength,0,3));
    glUniform1f(glGetUniformLocation(compositeProgram_,"vignetteStrength"),Clamp(effects_.vignetteStrength,0,.95f));
    glUniform1f(glGetUniformLocation(compositeProgram_,"edgeBlurStrength"),Clamp(effects_.edgeBlurStrength,0,1));
    ScreenQuad();
    for(int i=2;i>=0;--i) { glActiveTexture(GL_TEXTURE0+i); glBindTexture(GL_TEXTURE_2D,0); }
    glUseProgram(0); drawingScene_=false;
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}
void Renderer::Polygon(const std::vector<Point>& p,Color c) {
    SetColor(c); glBegin(GL_POLYGON);
    for(const auto& v:p) glVertex2f(v.x,v.y); glEnd();
}
void Renderer::Rect(float x,float y,float w,float h,Color c) { Polygon({{x,y},{x+w,y},{x+w,y+h},{x,y+h}},c); }
void Renderer::Ellipse(float x,float y,float rx,float ry,Color c) {
    SetColor(c); glBegin(GL_TRIANGLE_FAN); glVertex2f(x,y);
    for(int i=0;i<=32;++i) { float a=i*6.2831853f/32; glVertex2f(x+std::cos(a)*rx,y+std::sin(a)*ry); } glEnd();
}
void Renderer::Text(float x,float y,const std::string& s,Color c,bool large) {
    // GLUT bitmap text uses the fixed pipeline, including labels inside the HDR scene.
    if(drawingScene_) { glUseProgram(0); c.r=std::pow(c.r,2.2f); c.g=std::pow(c.g,2.2f); c.b=std::pow(c.b,2.2f); }
    glColor4f(c.r,c.g,c.b,c.a); glRasterPos2f(x,y);
    for(unsigned char ch:s) glutBitmapCharacter(large?GLUT_BITMAP_HELVETICA_18:GLUT_BITMAP_HELVETICA_12,ch);
    if(drawingScene_) glUseProgram(sceneProgram_);
}
void Renderer::DrawSolidRect(float x,float y,float,float s,float r,float g,float b,float a) { Rect(width_*.5f+x-s*.5f,height_*.5f-y-s*.5f,s,s,Color(r,g,b,a)); }
