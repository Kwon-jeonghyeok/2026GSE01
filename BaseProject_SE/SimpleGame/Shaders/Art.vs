#version 120
attribute vec3 assetPosition;
attribute vec3 assetNormal;
attribute vec4 assetJoints;
attribute vec4 assetWeights;
attribute vec4 assetColor;
attribute vec3 assetEmission;
attribute vec4 instanceOrigin;
attribute vec4 instanceEffects;
uniform mat4 bones[28];
uniform bool useSkin;
uniform bool useInstances;
uniform vec4 originScaleYaw;
uniform vec4 drawEffects;
uniform vec2 viewport;
varying vec4 surface;
varying vec3 emission;
varying vec3 normal;
varying float hurt;
void main()
{
    vec4 p=vec4(assetPosition,1.0);
    vec3 n=assetNormal;
    if(useSkin)
    {
        mat4 skin=bones[int(assetJoints.x)]*assetWeights.x+
                  bones[int(assetJoints.y)]*assetWeights.y+
                  bones[int(assetJoints.z)]*assetWeights.z+
                  bones[int(assetJoints.w)]*assetWeights.w;
        p=skin*p;
        vec3 c0=skin[0].xyz,c1=skin[1].xyz,c2=skin[2].xyz;
        float determinant=dot(c0,cross(c1,c2));
        if(abs(determinant)>0.0000001)
            n=(cross(c1,c2)*n.x+cross(c2,c0)*n.y+cross(c0,c1)*n.z)/determinant;
        else n=mat3(skin)*n;
    }
    vec4 origin=useInstances?instanceOrigin:originScaleYaw;
    vec4 effects=useInstances?instanceEffects:drawEffects;
    float c=cos(origin.w),s=sin(origin.w);
    vec3 world=vec3(c*p.x+s*p.z,p.y,-s*p.x+c*p.z)*origin.z;
    vec2 screen=origin.xy+vec2((world.x-world.z)*32.0,(world.x+world.z)*16.0-world.y*32.0);
    gl_Position=vec4(screen.x/viewport.x*2.0-1.0,1.0-screen.y/viewport.y*2.0,
                     clamp(-(effects.x+world.x+world.z+world.y)/256.0,-0.99,0.99),1.0);
    normal=vec3(c*n.x+s*n.z,n.y,-s*n.x+c*n.z);
    surface=assetColor;
    emission=assetEmission*effects.y;
    hurt=effects.z;
}
