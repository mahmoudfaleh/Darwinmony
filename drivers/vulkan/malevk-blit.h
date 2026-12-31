// A recorded blit owns its coordinates. Pixel contents are read on queue submission.
struct Blit {
    VkImageBlit area;
    u32 sw,sh,sb,db;
    bool sourceBlue,destBlue,linear;
    static float coord(int pixel,int d0,int d1,int s0,int s1,u32 size){
        float pos=s0+(float(pixel-d0)+0.5f)*(s1-s0)/(d1-d0)-0.5f;
        return pos<0?0:pos>size-1?float(size-1):pos;
    }
    void run(const u8* src,u8* dst,u32 sp,u32 dp)const{
        auto s=area.srcOffsets,d=area.dstOffsets;
        int x0=d[0].x,x1=d[1].x,y0=d[0].y,y1=d[1].y;
        auto read=[&](u32 x,u32 y,u32 component)->float{
            if(sb==1&&component)return component==3?255:0;
            if(sourceBlue&&!(component&1))component=2-component;
            return src[y*sp+x*sb+component];
        };
        for(int y=y0<y1?y0:y1;y<(y0<y1?y1:y0);y++){
            float v=coord(y,y0,y1,s[0].y,s[1].y,sh);
            u32 top=u32(v),bottom=top+1<sh?top+1:top;
            for(int x=x0<x1?x0:x1;x<(x0<x1?x1:x0);x++){
                float u=coord(x,x0,x1,s[0].x,s[1].x,sw);
                u32 left=u32(u),right=left+1<sw?left+1:left;
                for(u32 c=0;c<db;c++){
                    float value;
                    if(linear){
                        float a=read(left,top,c)*(1-(u-left))+read(right,top,c)*(u-left);
                        float b=read(left,bottom,c)*(1-(u-left))+read(right,bottom,c)*(u-left);
                        value=a*(1-(v-top))+b*(v-top);
                    }else value=read(u32(u+0.5f),u32(v+0.5f),c);
                    dst[y*dp+x*db+(destBlue&&!(c&1)?2-c:c)]=u8(value+0.5f);
                }
            }
        }
    }
};
