#include "../source/icons.hpp"
#include "stb_image_write.h"
#include <vector>
int main(){
  int cw=80, ch=70, cols=kIconSlotCount, rows=3*3;
  int W=cols*cw, H=rows*ch; std::vector<uint8_t> sheet(W*H*4);
  for(int i=0;i<W*H;i++){ int y=i/W; bool dark=(y/ch)%2; sheet[i*4]=sheet[i*4+1]=sheet[i*4+2]=dark?40:200; sheet[i*4+3]=255;}
  int colors[3]={0,2,6};
  for(int s=1;s<4;s++) for(int c=0;c<3;c++) for(int k=0;k<kIconSlotCount;k++){
    auto px=draw_icon(k,(IconStyle)s,colors[c],64,56);
    int ox=k*cw+8, oy=((s-1)*3+c)*ch+7;
    for(int y=0;y<56;y++)for(int x=0;x<64;x++){ uint8_t*o=&sheet[((oy+y)*W+ox+x)*4]; const uint8_t*p=&px[(y*64+x)*4]; float a=p[3]/255.f; for(int j=0;j<3;j++) o[j]=o[j]*(1-a)+p[j]*a; }
  }
  stbi_write_png("/tmp/claude-1000/s/892043145244/scratchpad/icons.png",W,H,4,sheet.data(),W*4);
}
