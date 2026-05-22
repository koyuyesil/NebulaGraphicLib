#include "MathTypes.h"

namespace Nebula::App
{
    Mat4 Mat4::Identity() { Mat4 r{}; r.m = {1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}; return r; }
    Mat4 Mat4::Translation(const Vec3& t){ Mat4 r=Identity(); r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z; return r; }
    Mat4 Mat4::Scale(const Vec3& s){ Mat4 r=Identity(); r.m[0]=s.x; r.m[5]=s.y; r.m[10]=s.z; return r; }
    Mat4 Mat4::RotationXYZ(const Vec3& e){ const float cx=std::cos(e.x),sx=std::sin(e.x),cy=std::cos(e.y),sy=std::sin(e.y),cz=std::cos(e.z),sz=std::sin(e.z); Mat4 rx=Identity(),ry=Identity(),rz=Identity(); rx.m={1,0,0,0,0,cx,sx,0,0,-sx,cx,0,0,0,0,1}; ry.m={cy,0,-sy,0,0,1,0,0,sy,0,cy,0,0,0,0,1}; rz.m={cz,sz,0,0,-sz,cz,0,0,0,0,1,0,0,0,0,1}; return Multiply(Multiply(rz,ry),rx);} 
    Mat4 Mat4::Multiply(const Mat4& a,const Mat4& b){ Mat4 r{}; for(int row=0;row<4;++row){ for(int col=0;col<4;++col){ float s=0; for(int k=0;k<4;++k) s += a.m[row*4+k]*b.m[k*4+col]; r.m[row*4+col]=s; }} return r; }
}
