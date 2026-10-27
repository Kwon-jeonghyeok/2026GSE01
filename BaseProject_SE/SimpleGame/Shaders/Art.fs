#version 120
uniform bool linearTarget;
uniform float emissiveBoost;
varying vec4 surface;
varying vec3 emission;
varying vec3 normal;
varying float hurt;
void main()
{
    vec3 n=normal*inversesqrt(max(dot(normal,normal),0.0000001));
    if(!gl_FrontFacing)n=-n;
    float light=0.42+0.58*max(dot(n,normalize(vec3(-0.35,0.82,0.45))),0.0);
    vec3 rgb=surface.rgb*light+emission*emissiveBoost;
    rgb=mix(rgb,vec3(1.4,0.22,0.12),clamp(hurt*0.65,0.0,0.8));
    if(!linearTarget)rgb=pow(max(rgb,vec3(0.0)),vec3(1.0/2.2));
    gl_FragColor=vec4(rgb,surface.a);
}
