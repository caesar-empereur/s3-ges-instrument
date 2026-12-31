"""Export raw LVGL RGB565 frames. Run after both language passes."""
from pathlib import Path
from PIL import Image
import csv, hashlib, zipfile, re, collections
root=Path(__file__).resolve().parents[2]
src=root/'build/ui-archive'
out=root/'软著界面截图'
out.mkdir(exist_ok=True)
categories=['系统设置','显示设置','声音设置','仪表设置','传感器设置','记录与文件']
groups=['启动','姿态与导航','行车仪表','仪表主题','地图','主菜单','分类菜单','配置详情','交互与状态','电源提示','海拔与轨迹','航班雷达','隐藏页面_非默认功能']
titles={}
for line in (src/'zh/main/run.log').read_text(encoding='utf-8').splitlines():
 if line.startswith('TITLE '):
  _,c,i,t=line.split(' ',3)
  titles[int(c),int(i)]=t
assert len(titles)==27
fixed=dict(vin='车辆VIN码',boot_logo='品牌启动',boot_progress='系统初始化',imu='IMU航向_135度',alarm='车辆检测_超速与转速报警',pan='Z17_平移地图',file='SD卡文件详情',online_1='Wi-Fi已连接',online_2='蓝牙已连接',password='Wi-Fi密码输入',pause='OBD检测暂停',rec_1='轨迹记录中',plug='接入电源',power='关机进度',warn_1='低电量提醒',warn_2='即将关机')
dials={6:'时速表',9:'转速表',10:'车道仪表',11:'行车信息',12:'车辆检测'}
fixed.update(boot_loading='系统初始化_资源加载',full='滑动页面_已选满8项',saved='姿态归零_已保存',failed='姿态归零_失败',gyro='陀螺仪离线',
 offline_2='GPS无串口数据',offline_3='OBD未连接',auto='轨迹自动记录',nofix='地图_未定位',
 sd_1='SD卡读取中',sd_2='SD卡空目录',sd_3='SD卡读取任务失败',sd_4='SD卡读取错误',
 track_1='轨迹等待定位',track_3='轨迹写入失败',track_4='轨迹任务启动失败')
extra={
 'panels':{'att2':'02_飞行姿态_样式2','att3':'02_飞行姿态_样式3','att_fps':'02_姿态3_帧率叠加','att_live':'02_姿态3_飞行数据',
 'picker2':'04_姿态样式2选择','picker':'04_姿态样式3选择','drawer':'09_下拉状态栏','drawer_empty':'09_下拉状态栏_无信号',
 'obd':'03_OBD行车信息','vin':'03_VIN详情','details':'03_OBD第二屏_车辆检测','vin_0':'03_VIN未连接','vin_2':'03_VIN读取中','vin_4':'03_VIN暂无数据',
 'g_meter':'13_G力球_运动','g_empty':'13_G力球_无数据'},
 'radar':{'offline':'12_未连接Wi-Fi','radar':'12_GPS定位_附近航班','ip':'12_IP估算_附近航班','stale':'12_航班数据过期',
 'state_1':'12_等待对时','state_2':'12_正在定位','state_3':'12_正在获取数据','state_4':'12_暂无航班','state_5':'12_数据不可用','state_6':'12_请求限额'},
 'gps':{'gps':'02_GPS定位_海拔1286米','gps_empty':'02_GPS未定位_公制','alt':'11_海拔变化曲线','alt_empty':'11_海拔轨迹待采样',
 'alt_nofix':'11_海拔未定位',**{'alt_'+str(n):'11_海拔_'+str(n)+'米' for n in [9,86,8888,-430,30000]}}}
def label(key):
 k=key[3:]
 if k in fixed:return fixed[k]
 kind,*a=k.split('_')
 n,*b=map(int,a)
 if kind=='radio':return ('Wi-Fi' if n==1 else '蓝牙')+'_'+['已关闭','搜索中','连接中','无设备','操作失败','认证失败'][b[0]]
 if kind=='online':return f'Z{n:02}_在线模式_'+('SD底图' if n==17 else '未加载瓦片')
 if kind=='att':return ('车载坡度仪' if n==8 else '飞行姿态仪')+'_'+['水平','横滚18度_俯仰9度','横滚负23度_俯仰负12度','静止校准','IMU离线'][b[0]]
 if kind=='gps':return 'GPS_'+['未定位','已定位_节与米','已定位_公里每小时与英尺','已定位_公里每小时与米'][n]
 if kind=='compass':return f'GPS航向_{n:03}度'
 if kind=='empty':return dials[n]+'_无数据'
 if kind in ['dash','picker']:
  if n>10:return dials[n]+'_已连接'
  theme=(['琥珀车道','青色车道','赤红车道'] if n==10 else [('金黄双环' if n==6 else '青色双环'),'三色双环','三色填充'])[b[0] if kind=='picker' else b[1]]
  if kind=='picker':return dials[n]+'_选择'+theme
  r,t,i=b
  if n==9:return f'转速表_{theme}_{[0,1800,3500,5300,7000][i]:04}RPM'
  if n==6:return f'时速表_{240<<r}量程_{theme}_{i*(60<<r):03}kmh'
  return f'车道仪表_{theme}_{40*i:03}kmh'
 if kind=='map':return f'Z{n:02}_离线地图'
 if kind=='button':return 'Z17_'+['放大','缩小','定位'][n-5]+'按键'
 if kind=='main':return categories[n-1]
 if kind in ['list','config']:return categories[n-1]+'_'+titles[n,b[0]]
 if kind=='theme':return '菜单主题_'+['青色','橙色','白色','透明'][n]
 raise ValueError(key)
chosen=set("""01_boot_logo 01_boot_progress 02_att_8_1 02_att_2_1 02_compass_068 02_gps_3
03_dash_06_0_0_2 03_dash_09_0_1_2 03_dash_10_0_0_2 03_dash_11_0_0_0 03_dash_12_0_0_0
04_picker_06_2 05_map_16 06_main_04 07_list_05_03 08_config_01_04 08_config_02_03
08_config_03_05 08_config_04_04 08_config_05_01 08_config_05_03 08_config_05_04
08_config_06_02 09_rec_1 panels/att3 panels/drawer gps/alt radar/radar 09_online_2 10_power""".split())
rows=[];seen=set()
for lang in ['zh','en']:
 files={}
 for key in (src/lang/'main/run.log').read_text(encoding='utf-8').splitlines():
  if re.match(r'^\d\d_',key):files[key]=(key[:2],label(key),src/lang/'main'/(key+'.raw'))
 for mode,frames in extra.items():
  for key,title in frames.items():
   files[mode+'/'+key]=(title[:2],title[3:],src/lang/mode/(key+'.raw'))
 for key,(section_id,name,source) in sorted(files.items(),key=lambda f:(f[1][0],f[0]!='01_boot_logo',f[0])):
  raw=source.read_bytes()
  assert len(raw)==460800
  digest=hashlib.sha256(raw).digest()
  if digest in seen:continue
  seen.add(digest)
  section=section_id+'_'+groups[int(section_id)-1]
  version='中文' if lang=='zh' else '英文补充'
  rel=Path(version)/section/f'{len(rows)+1:03}_{name}.png'
  path=out/rel;path.parent.mkdir(parents=True,exist_ok=True)
  im=Image.frombytes('RGB',(480,480),raw,'raw','BGR;16')
  assert im.getbbox()
  im.save(path)
  with Image.open(path) as test:
   assert test.size==(480,480) and test.format=='PNG'
   test.verify()
  rows.append((version,section,name,rel.as_posix(),lang=='zh' and key in chosen))
assert sum(r[-1] for r in rows)==len(chosen)==30
assert sum(v=='中文' and g.startswith('08_') for v,g,*_ in rows)==27
note="""ESP32-S3 仪表软件界面截图
共 %d 张独立 PNG，原始分辨率 480×480。双击“截图索引.html”可筛选、搜索并查看原图。精选包提供 30 张中文示例。

采集方法
在 Windows 主机上编译本工程的 LVGL、界面源码、字体和仪表资源，使用 16 位 RGB565 全帧缓冲输出，转换为 PNG。未连接读取屏幕，未刷写设备。展示当前可选的 11 个仪表页面（同时启用上限 8 个）、6 类菜单和 27 个设置页，以及部分交互与提示。第 13 组为工程中保留的 G 力球页面，当前版本未向用户开放。英文补充仅保留与中文像素不同的画面。未遍历全部选项组合、动画帧和异常情形。

数据与说明
第 01 组依次为商标静态启动画面（显示 1 秒，底部署名手工阳）与系统初始化进度。航班雷达、GPS、姿态、OBD、系统负载、无线设备、电池与存储等为演示输入，不代表实测。示例定位在深圳。时速表量程为 240、480、960 km/h，转速表量程为 7000 RPM。取样为 0%%、25%%、50%%、75%%、100%%。程序按百转取整，因此 1750 和 5250 RPM 在数字区显示为 1800 和 5300。车道仪表无固定表盘上限，示例为 0 至 160 km/h。
离线地图使用本机 shenzhen-0-17 和 quanguo-11 瓦片。Z0 至 Z3 受世界边界和本地覆盖范围影响存在留白。优先选用 Z4 至 Z17。在线模式仅模拟联网状态，没有发起地图下载。Z17 显示本地底图，Z18 至 Z25 为未加载瓦片的界面。底图属于外部素材，请在使用前核对来源及署名。
"""%len(rows)
(out/'采集说明.txt').write_text(note,encoding='utf-8-sig')
with (out/'截图清单.csv').open('w',encoding='utf-8-sig',newline='') as f:
 w=csv.writer(f);w.writerow(['语言','分组','画面','文件','精选'])
 for v,g,n,p,s in rows:w.writerow([v,g,n,p,'是' if s else ''])
html="""<!doctype html><html lang=zh-CN><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>仪表软件 · 截图库</title>
<style>body{background:#101720;color:#f7fbff;font:15px system-ui;margin:3vw}h1{font-size:30px}p,small{color:#abc0d5}nav{position:sticky;top:0;background:#101720ee;padding:12px 0;z-index:1}input,select,button{border:1px solid #3d5366;padding:10px;color:white;background:#203040;border-radius:7px;margin:3px}button.active{background:#006b65}main{display:grid;grid-template-columns:repeat(auto-fill,minmax(218px,1fr));gap:18px}a{color:inherit;text-decoration:none}main a{border-radius:12px;background:#1c2836;overflow:hidden}main a:hover{outline:2px solid #36daca}img{display:block;width:100%;aspect-ratio:1}div{padding:14px;line-height:1.7}b, p a{color:#65dfce}</style>
<h1>ESP32-S3 仪表软件 · 截图库</h1><p>480 × 480 PNG　／　LVGL 主机渲染　／　演示数据　 · 　点击画面打开原图　 · 　<a href="采集说明.txt">采集说明</a></p>
<nav><button id=pick>精选 30 张</button><select id=lang><option value="">全部语言</option><option>中文</option><option>英文补充</option></select><select id=group><option value="">全部分组</option>"""
html+=''.join(f'<option>{g}</option>' for g in sorted(set(r[1] for r in rows)))+'</select><input id=q placeholder="搜索转速、GPS、Z12…"><b id=count></b></nav><main>'
for v,g,n,p,s in rows:
 html+=f'<a target="_blank" href="{p}" data-pick="{int(s)}" data-lang="{v}" data-group="{g}"><img loading=lazy src="{p}" alt="{n}"><div><small>{Path(p).name[:3]}　{v} · {g[3:]}</small><br>{n.replace("_"," · ")}</div></a>'
html+='''</main><script>
const [pick,lang,group,q,count]=['pick','lang','group','q','count'].map(k=>document.getElementById(k));
function filter(){let n=0;for(const a of document.querySelectorAll('main a')){
a.hidden=(pick.classList.contains('active')&&a.dataset.pick!='1')||(lang.value&&a.dataset.lang!=lang.value)||(group.value&&a.dataset.group!=group.value)||!a.textContent.toLowerCase().includes(q.value.trim().toLowerCase());if(!a.hidden)n++}count.textContent='　'+n+' 张';scrollTo(0,0)}
pick.onclick=()=>{pick.classList.toggle('active');lang.value=group.value=q.value='';filter()};lang.onchange=group.onchange=q.oninput=filter;filter()</script></html>'''
(out/'截图索引.html').write_text(html,encoding='utf-8')
for short in [False,True]:
 archive=root/('软著精选30张.zip' if short else '软著界面截图.zip')
 with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
  for v,g,n,p,s in rows:
   if not short or s:z.write(out/p,Path(p).name if short else p)
  for t in (['采集说明.txt'] if short else ['截图索引.html','采集说明.txt','截图清单.csv']):z.write(out/t,t)
 with zipfile.ZipFile(archive) as z:
  assert z.testzip() is None
  assert sum(n.endswith('.png') for n in z.namelist())==(30 if short else len(rows))
  if not short:
   links=re.findall(r'(?:href|src)="([^"]+)"',html)
   assert all(n in z.namelist() and (out/n).is_file() for n in links)
   print(len(links),'links verified')
print(collections.Counter(v for v,*rest in rows),len(rows))
