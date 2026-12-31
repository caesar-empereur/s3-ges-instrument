// Run with Node and @napi-rs/canvas installed. The resource packer consumes dash.bin.
const {createCanvas,Path2D,GlobalFonts}=require('@napi-rs/canvas'),fs=require('fs')
GlobalFonts.registerFromPath('C:/Windows/Fonts/msyhbd.ttc','CN')
GlobalFonts.registerFromPath('C:/Windows/Fonts/arialbd.ttf','Bold')
const cv=createCanvas(480,480),g=cv.getContext('2d'),blocks=[]
const cyan='#00ffff',amber='#ffbf00',red='#ff2034',white='#f5f8ff',muted='#97abbf'
function rect(x,y,w,h,c,r=0){
 g.fillStyle=c;g.beginPath();g.roundRect(x,y,w,h,r);g.fill()
}
function text(s,x,y,size,col=white,font='Bold'){
 g.fillStyle=col;g.font=size+'px '+font;g.textAlign='center';g.textBaseline='middle';g.fillText(s,x,y)
}
function line(x,y,u,v,c,w){
 g.beginPath();g.moveTo(x,y);g.lineTo(u,v);g.lineWidth=w;g.strokeStyle=c;g.stroke()
}
function arc(x,y,r,start,end,c,w){
 g.beginPath();g.arc(x,y,r,start*Math.PI/180,end*Math.PI/180);g.strokeStyle=c;g.lineWidth=w;g.stroke()
}
function save(w=480,h=480){
 let a=g.getImageData(0,0,w,h).data,b=Buffer.alloc(w*h*2)
 for(let i=0;i<a.length;i+=4)b.writeUInt16LE((a[i]>>3)<<11|(a[i+1]>>2)<<5|(a[i+2]>>3),i/2)
 blocks.push(b)
}
function base(){
 let gr=g.createRadialGradient(240,220,6,240,220,290)
 gr.addColorStop(0,'#131a25');gr.addColorStop(1,'#010306')
 rect(0,0,480,480,gr)
}
for(let max of [240,480,960,7000]){
 base()
 let rpm=max==7000,n=rpm?7:12
 arc(240,240,193,135,405,'#383c40',72)
 arc(240,240,233,135,405,rpm?cyan:'#ffdf00',16/3)
 arc(240,240,154,135,405,rpm?cyan:'#ffdf00',4)
 for(let i=0;i<=n*5;i++){
  let rad=(135+i*54/n)*Math.PI/180,u=Math.cos(rad),v=Math.sin(rad),major=i%5==0
  let r=major?203:214
  line(240+u*r,240+v*r,240+u*226,240+v*226,'#ffffff',major?4:2)
  let offset=i==0?5:i==n*5?-7:0
  if(major)text(String(rpm?i/5:i*max/(5*n)),240+181*Math.cos(rad+offset*.0174533),240+181*Math.sin(rad+offset*.0174533),rpm?36:26)
 }
 if(rpm)text('RPM × 1000',240,130,22,amber)
 text('KM/H',240,282,24,white)
 text('RPM',240,359,17,muted)
 save()
}
const horizon=300,depth=480-horizon
const heat=g.createRadialGradient(240,horizon+1,1,240,horizon+1,358)
heat.addColorStop(0,'#ffb300');heat.addColorStop(.36,'#a65300');heat.addColorStop(.65,'#522600');heat.addColorStop(1,'#190d01')
// Keep the glow close to the horizon and out of the speed/unit field.
g.save()
g.translate(0,horizon);g.scale(1,.16);g.translate(0,-horizon)
rect(0,horizon-horizon/.16,480,horizon/.16,heat)
g.restore()
rect(0,horizon,480,depth,heat)
// Shade the lower readouts before drawing text, lane edges and markings.
const shade=g.createLinearGradient(0,horizon,0,460)
shade.addColorStop(0,'#10090100')
shade.addColorStop(.45,'#10090191')
shade.addColorStop(1,'#100901cc')
rect(0,horizon,480,depth,shade)
for(let i=0;i<4;i++){
 const x=[72,350,72,408][i],y=i<2?34:397
 text(['RPM','水温 °C','电压 V','油量 %'][i],x,y,18,'#ffca54','CN')
}
text('KM/H',240,251,24,'#fff1be')
let sky=g.createLinearGradient(0,horizon-20,0,horizon)
sky.addColorStop(0,'#ffab0000');sky.addColorStop(1,'#ffbc00d0')
rect(0,horizon-20,480,20,sky)
function polygon(path,color){g.fillStyle=color;g.fill(new Path2D(path))}
polygon(`M211 ${horizon} L269 ${horizon} L365 480 L115 480Z`,'#301c05')
for(let i=0;i<7;i++){
 const y=horizon+Math.pow(i/7,2)*depth,d=29+96*(y-horizon)/depth
 line(240-d,y,240+d,y,'#684009',1)
}
for(let side of [-1,1]){
 for(let k=0;k<2;k++)line(240+side*(29+k*6),horizon,240+side*(125+k*11),480,k?'#ff9800':'#ffe071',k?2:5)
}
line(0,horizon,480,horizon,'#ffbb56',2)
save()
// Alpha masks used by the same renderer on the board and in host previews.
for(const [chars,w,h,size] of [['0123456789-',96,160,154],['0123456789-.:',30,48,43]]){
 for(const ch of chars){
  g.clearRect(0,0,w,h)
  text(ch,w/2,h/2,size)
  const a=g.getImageData(0,0,w,h).data
  blocks.push(Buffer.from(a.filter((_,i)=>i%4==3)))
 }
}
// Pack each annulus pixel once by its clockwise angle from the left zero.
// All four scales share the same 1080 quarter-degree slices.
const slices=Array.from({length:1080},()=>[])
for(let y=0;y<480;y++)for(let x=0;x<480;x++){
 const dx=x-239.5,dy=y-239.5,r=Math.hypot(dx,dy)
 if(r<157||r>=229)continue
 const k=Math.floor(((Math.atan2(dy,dx)*180/Math.PI+225)%360)*4)
 if(k<1080)slices[k].push(x+y*480+(r>=201?1<<18:0))
}
const offsets=Buffer.alloc(1081*4),points=Buffer.alloc(slices.flat().length*3)
let pos=0
slices.forEach((slice,i)=>{
 // Bits 19..22 identify plain grey pixels in each of the four dials.
 // Bit 23 marks the extremal pixels needed for the dirty rectangle.
 const pixels=slice.map(v=>v&0x3ffff)
 const xs=pixels.map(p=>p%480),ys=pixels.map(p=>Math.floor(p/480))
 const edges=[xs.indexOf(Math.min(...xs)),xs.indexOf(Math.max(...xs)),
              ys.indexOf(Math.min(...ys)),ys.indexOf(Math.max(...ys))]
 slice.forEach((point,j)=>{
  for(let dial=0;dial<4;dial++)
   if(blocks[dial].readUInt16LE(pixels[j]*2)===0x39e8)point|=1<<(19+dial)
  if(edges.includes(j))point|=1<<23
  points.writeUIntLE(point,pos,3);pos+=3
 })
 offsets.writeUInt32LE(pos,(i+1)*4)
})
blocks.push(offsets,points)
// Aligned RGB565 captions for the theme chooser, read directly from flash.
blocks.push(Buffer.alloc((4-pos%4)%4))
for(const [title,num] of [['金黄双环',1],['青色双环',1],['三色双环',2],['三色填充',3],
                          ['琥珀车道',1],['青色车道',2],['赤红车道',3]]){
 rect(0,0,152,64,'#151d29')
 text(title,76,19,23,white,'CN')
 text(num+' / 3   点按确认',76,48,15,'#b4c3d5','CN')
 save(152,64)
}
// Pre-render the gear indicators so gear changes only require a small RGB565 blit.
for(const label of ['--','P','R','N','D1','D2','D3','D4','D5','D6','D7','D8']){
 const ink=label=='--'?muted:label=='R'?'#ff715b':label=='N'?'#64f7a3':label=='P'?'#72cdff':cyan
 rect(0,0,152,96,'#000000')
 rect(1,1,150,94,ink,23)
 rect(4,4,144,88,'#081522',20)
 g.font='94px Bold'
 const m=g.measureText(label)
 text(label,76,48+(m.actualBoundingBoxAscent-m.actualBoundingBoxDescent)/2,94,ink)
 save(152,96)
}
fs.writeFileSync(__dirname+'/dash.bin',Buffer.concat(blocks))
