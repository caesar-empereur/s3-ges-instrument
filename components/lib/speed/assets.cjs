// Run with Node and @napi-rs/canvas installed. The SPIFFS packer consumes dash.bin.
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
const labels=['时钟','水温','电压','油耗','行驶时间','行驶里程 A','车辆 VIN 码','空燃比例','行驶里程 B','加速测试','刹车测试','涡轮压力','全车数据流','故障清除','超速报警','低压报警','水温报警','转速报警']
const units=['北京时间','°C','V','L/h','时 : 分 : 秒','km','','目标 AFR','km','0-100 km/h · s','100-0 km/h · s','kPa','PID · 有效项','故障码 · 只读','km/h','V','°C','RPM']
const colors=['6955bd','d34537','208962','b87917','00877d','39784e','bc5e1c','884aa6','39784e','db6720','cd3346','008779','8055bf','907043','cf3a2f','c67d16','d63d38','d42e50']
const shapes=[
 'M0 -11V0H9',
 'M-3 5V-15M-3 -11H6M-3 -5H4M-15 8Q-11 4 -7 8T1 8T9 8T17 8M-13 14Q-9 10 -5 14T3 14T11 14',
 'M-16 -8H16V10H-16ZM-10 -8V-12H-6V-8M6 -8V-12H10V-8M-11 1H-5M5 1H11M8 -2V4',
 'M-12 13V-13H4V13M-15 13H7M-11 -3H4M4 0Q9 0 9 5V9Q14 13 14 7V-6L10 -10',
 'M-13 2A13 13 0 0 1 13 2M0 -7V1H-6M-15 9H15L10 4M15 9L10 14',
 'M-14 9H14L9 4M14 9L9 14',
 'M-15 -10H15V10H-15ZM-10 -5V5M-5 -5V5M-1 -5V5M6 -5V5M10 -5V5',
 'M-14 -9H-3V9H-14ZM-16 11H0M-14 -2H-3M3 -6Q6 -10 10 -6T17 -6M3 1Q6 -3 10 1T17 1M3 8Q6 4 10 8T17 8',
 5,'M-14 9A16 16 0 0 1 12 -10M-2 4L9 -7M-12 0H-9M-7 -8L-5 -5M1 -12V-9',
 'M-2 -5A5 5 0 1 0 -2 5A5 5 0 1 0 -2 -5M-1 -14A14 14 0 1 0 12 4M2 -14Q13 -12 14 0H7Q5 -5 2 -6Z',
 'M-2 -11H15V-4H9A12 12 0 1 1 -2 -11M-2 -6A7 7 0 1 0 -2 8A7 7 0 0 0 -2 -6M-2 -4V6M-7 1H3',
 '', 'M-13 -13L-9 -9L-6 -12L-9 -16Q-1 -16 -3 -7L14 10L10 14L-7 -3Q-16 -2 -13 -13M-14 12L-5 3M4 -5L12 -13L15 -10L7 -2',
 'M-16 0A16 16 0 0 1 16 0M0 0L7 -10',2,1,14]
for(let i=0;i<18;i++){
 if(i%9===0)rect(0,0,480,480,'#030608')
 let x=80+i%3*160,y=80+Math.floor(i%9/3)*160
 rect(x-76,y-76,152,152,'#10161e',20)
 g.save();g.translate(x,y-47)
 g.fillStyle='#'+colors[i];g.beginPath();g.arc(0,0,23,0,7);g.fill()
 g.lineCap='round';g.lineJoin='round';g.lineWidth=2.5;g.strokeStyle=white
 let shape=shapes[i]
 g.stroke(new Path2D(typeof shape=='number'?shapes[shape]:shape))
 if(!i)arc(0,0,16,0,360,white,2.5)
 if(i==5||i==8)text('A B',0,-6,16)
 if(i==12)text('PID',0,0,18)
 if(i==14||i==17)text(i==14?'KM/H':'RPM',0,9,11)
 g.restore()
 text(labels[i],x,y-9,19,'#d3dee8','CN')
 if(i===6){
  rect(x-58,y+12,116,46,'#263849',14)
  text('点击查看',x-7,y+34,19,cyan,'CN')
  g.strokeStyle=cyan;g.lineWidth=2
  g.stroke(new Path2D('M'+(x+38)+' '+(y+28)+'l6 6 -6 6'))
 }
 text(units[i],x,y+54,15,muted,'CN')
 if(i%9===8)save()
}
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
