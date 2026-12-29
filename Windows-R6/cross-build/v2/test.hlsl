cbuffer Signals : register(b0) { float4 pcm[960]; uint channels; uint validCount; uint2 padding; };
RWStructuredBuffer<uint> winners : register(u0);
groupshared uint bestKey;
[numthreads(416,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
 if(lane==0)bestKey=0;
 GroupMemoryBarrierWithGroupSync();
 uint a=group.x;
 uint key=0;
 if(lane<=400 && lane+80<=validCount){
  [loop] for(uint b=0;b<channels;b++){
   if(a==b)continue;
   float xx=0,yy=0,xy=0,sx=0,sy=0,sd=0;
   [loop] for(uint k=0;k<80;k++){
    float x=pcm[(400+k)*2+(a>>2)][a&3],y=pcm[(400+k-lane)*2+(b>>2)][b&3];
    xx+=x*x;yy+=y*y;xy+=x*y;
    if(k>=60){sx+=x*x;sy+=y*y;sd+=x*y;}
   }
   if(xx>0.000008 && yy>=3.16*xx && xy*xy>0.60*xx*yy && sx*2<=sy && sd*sd>=0.45*sx*sy){
    uint score=(uint)(saturate(xy*xy/(xx*yy))*1048575.0);
    key=max(key,(score<<12)|(b<<9)|lane);
   }
  }
 }
 InterlockedMax(bestKey,key);
 GroupMemoryBarrierWithGroupSync();
 if(lane==0) winners[a]=bestKey;
}
