#include <SPI.h>
#include <Ethernet.h>
#include <EEPROM.h>

#define W25_CS   PB12
#define W25_SCK  PB13
#define W25_MISO PB14
#define W25_MOSI PB15
#define W25_WEB_HEADER_ADDR 0x000000UL
#define W25_WEB_DATA_ADDR   0x001000UL
#define W25_WEB_MAGIC       0x4D415850UL
#define W25_WEB_VERSION     1UL
#define W25_WEB_ASSET_COUNT 4
#define W25_PAGE_HOME       0
#define W25_PAGE_LOGIN      1
#define W25_PAGE_RTC        2
#define W25_PAGE_LOGS       3
#define W25_WEB_MAX_LENGTH  0x0EF000UL


SPIClass *w25SPI = nullptr;
bool w25Ready = false;
uint32_t w25JedecId = 0;

struct W25WebAsset {
  uint32_t address;
  uint32_t length;
};

struct W25WebHeader {
  uint32_t magic;
  uint32_t version;
  uint32_t count;
  W25WebAsset assets[W25_WEB_ASSET_COUNT];
};

// همان صفحه‌ی اصلی فعلی؛ این نسخه فقط یک‌بار توسط این اسکچ روی W25 نوشته می‌شود.
IPAddress ip, subnet, gateway;
W25WebHeader webHeader;
uint32_t webBytes = 0;

void renderHomePageBody(Print &client) {
  client.println("<!DOCTYPE html><html>");
  client.println("<head>");
  client.println("<meta charset='utf-8'>");
  client.println("<meta name='viewport' content='width=device-width, initial-scale=1.0'>");
  client.println("<title>Maxa Relay</title>");

  client.println("<style>");

  client.println("body{margin:0;padding:0;background:#efeff2;font-family:'Ravi',Tahoma,sans-serif;direction:rtl;}");
  client.println("button,input{font-family:inherit;}");

  client.println(".card{");
  client.println("width:430px;");
  client.println("margin:20px auto;");
  client.println("background:white;");
  client.println("border-radius:22px;");
  client.println("padding:22px;");
  client.println("box-shadow:0 0 15px rgba(0,0,0,0.08);");
  client.println("}");

  client.println(".topbar{");
  client.println("display:flex;");
  client.println("justify-content:space-between;");
  client.println("align-items:center;");
  client.println("margin-bottom:25px;");
  client.println("direction:ltr;");
  client.println("}");

  client.println(".logoutBtn{");
  client.println("border:3px solid red;");
  client.println("background:white;");
  client.println("color:red;");
  client.println("font-family:'Ravi',Tahoma,sans-serif;");
  client.println("padding:6px 14px;");
  client.println("width:68px;");
  client.println("height:36px;");
  client.println("box-sizing:border-box;");
  client.println("border-radius:8px;");
  client.println("font-size:14px;");
  client.println("font-weight:bold;"); 
  client.println("cursor:pointer;");
  client.println("}");

  client.println(".logo{");
  client.println("font-size:30px;");
  client.println("font-weight:bold;");
  client.println("color:#0d223d;");
  client.println("}");

  client.println(".switchCard{");
  client.println("border:1px solid #ddd;");
  client.println("border-radius:14px;");
  client.println("padding:14px;");
  client.println("background:white;");
  client.println("text-align:center;");
  client.println("}");

  client.println(".switchCardTitle{");
  client.println("font-size:14px;");
  client.println("font-weight:bold;");
  client.println("color:#444;");
  client.println("margin-bottom:12px;");
  client.println("}");

  client.println(".switchStatus{");
  client.println("margin-top:10px;");
  client.println("font-size:13px;");
  client.println("font-weight:bold;");
  client.println("}");

  client.println(".onText{color:#2cab55;}");
  client.println(".offText{color:#d43b3b;}");

  client.println(".sectionTitle{");
  client.println("font-size:17px;");
  client.println("font-weight:bold;");
  client.println("color:#222;");
  client.println("margin-top:35px;");
  client.println("margin-bottom:8px;");
  client.println("}");

  client.println(".subTitle{");
  client.println("font-size:15px;");
  client.println("color:#777;");
  client.println("margin-bottom:20px;");
  client.println("}");

  client.println(".row{");
  client.println("display:flex;");
  client.println("justify-content:space-between;");
  client.println("align-items:center;");
  client.println("margin-bottom:25px;");
  client.println("}");

  client.println(".switchBox{text-align:center;}");

  client.println(".switchText{");
  client.println("font-size:14px;");
  client.println("color:#555;");
  client.println("margin-bottom:10px;");
  client.println("}");

  client.println(".switch{");
  client.println("position:relative;");
  client.println("display:inline-block;");
  client.println("width:36px;");
  client.println("height:18px;");
  client.println("}");

  client.println(".switch input{display:none;}");

  client.println(".slider{");
  client.println("position:absolute;");
  client.println("cursor:pointer;");
  client.println("top:0;");
  client.println("left:0;");
  client.println("right:0;");
  client.println("bottom:0;");
  client.println("background:#ccc;");
  client.println("transition:.3s;");
  client.println("border-radius:34px;");
  client.println("}");

  /* ✅ FIX فقط این بخش */
  client.println(".toggleInput{");
  client.println("position:relative;");
  client.println("border:1px solid #ddd;");
  client.println("border-radius:14px;");
  client.println("padding:14px 14px 14px 55px;");
  client.println("background:white;");
  client.println("min-height:70px;");
  client.println("box-sizing:border-box;");
  client.println("}");

  client.println(".toggleSwitchWrap{");
  client.println("position:absolute;");
  client.println("left:12px;");
  client.println("top:50%;");
  client.println("transform:translateY(-50%);");
  client.println("}");

  client.println(".toggleLabel{");
  client.println("position:absolute;");
  client.println("top:-9px;");
  client.println("right:12px;");
  client.println("background:white;");
  client.println("padding:0 6px;");
  client.println("font-size:10px;");
  client.println("font-weight:bold;");
  client.println("color:#666;");
  client.println("}");

  client.println(".toggleStatus{");
  client.println("font-size:10px;");
  client.println("font-weight:bold;");
  client.println("margin-top:8px;");
  client.println("color:#777;");
  client.println("}");

  client.println(".inputGroup{");
  client.println("position:relative;");
  client.println("margin-top:12px;");
  client.println("}");

  client.println(".inputGroup input{");
  client.println("width:100%;");
  client.println("padding:14px 10px 10px 10px;");
  client.println("border:1px solid #ddd;");
  client.println("border-radius:12px;");
  client.println("font-size:15px;");
  client.println("background:white;");
  client.println("box-sizing:border-box;");
  client.println("outline:none;");
  client.println("}");

  client.println(".inputGroup label{");
  client.println("position:absolute;");
  client.println("top:-9px;");
  client.println("right:12px;");
  client.println("background:white;");
  client.println("padding:0 6px;");
  client.println("font-size:10px;");
  client.println("color:#777;");
  client.println("font-weight:bold;");
  client.println("}");

  client.println(".slider:before{");
  client.println("position:absolute;");
  client.println("content:'';");
  client.println("height:12px;");
  client.println("width:12px;");
  client.println("left:3px;");
  client.println("bottom:3px;");
  client.println("background:white;");
  client.println("transition:.3s;");
  client.println("border-radius:50%;");
  client.println("}");

  client.println("input:checked + .slider{background:#41b6e6;}");
  client.println("input:checked + .slider:before{transform:translateX(20px);}");


  client.println(".grid{");
  client.println("display:grid;");
  client.println("grid-template-columns:1fr 1fr 1fr;");
  client.println("gap:14px;");
  client.println("margin-top:15px;");
  client.println("}");

  client.println(".label{");
  client.println("font-size:13px;");
  client.println("color:#666;");
  client.println("margin-bottom:7px;");
  client.println("}");

  client.println(".saveBtn{");
  client.println("margin-top:25px;");
  client.println("background:#08233d;");
  client.println("color:white;");
  client.println("border:none;");
  client.println("font-family:'Ravi',Tahoma,sans-serif;");
  client.println("padding:6px 14px;");
  client.println("width:68px;");
  client.println("height:36px;");
  client.println("box-sizing:border-box;");
  client.println("border-radius:8px;");
  client.println("font-size:14px;");
  client.println("font-weight:bold;");
  client.println("cursor:pointer;");
  client.println("}");

  client.println(".logBtn{text-align:center;line-height:36px;padding:0;vertical-align:middle;}");

  client.println(".divider{");
  client.println("height:1px;");
  client.println("background:#eee;");
  client.println("margin-top:25px;");
  client.println("margin-bottom:25px;");
  client.println("}");

  client.println("</style>");
  client.println("</head>");
  client.println("<body>");

  client.println("<div class='card'>");

  /* TOPBAR */
  client.println("<div class='topbar'>");
  client.println("<div><button id='clockBtn' class='logoutBtn' style='font-size:10px;line-height:12px;padding:2px 1px;overflow:hidden;white-space:nowrap' onclick=\"location.href='/rtc'\">--/--/----</button></div>");
  client.println("<div class='logo'>maxa</div>");
  client.println("<div><button onclick=\"window.location='/logout'\" class='logoutBtn'>خروج</button></div>");
  client.println("</div>");

  /* RELAYS (بدون تغییر) */
  client.println("<div class='sectionTitle'>تنظیمات کلی</div>");
  client.println("<div class='grid'>");

  /* relay1 */
  client.println("<div class='toggleInput'>");
  client.println("<div class='toggleLabel'>رله اول</div>");

  client.println("<div class='toggleStatus'>...</div>");

  client.println("<div class='toggleSwitchWrap'>");
  client.println("<label class='switch'>");

  client.println("<input type='checkbox' onclick=\"window.location.href='/toggle1?'\">");

  client.println("<span class='slider'></span>");
  client.println("</label>");
  client.println("</div>");
  client.println("</div>");

  /* relay2 */
  client.println("<div class='toggleInput'>");
  client.println("<div class='toggleLabel'>رله دوم</div>");

  client.println("<div class='toggleStatus'>...</div>");

  client.println("<div class='toggleSwitchWrap'>");
  client.println("<label class='switch'>");

  client.println("<input type='checkbox' onclick=\"window.location.href='/toggle2?'\">");

  client.println("<span class='slider'></span>");
  client.println("</label>");
  client.println("</div>");
  client.println("</div>");

  /* security */
  client.println("<div class='toggleInput'>");
  client.println("<div class='toggleLabel'>امنیت</div>");

  client.println("<div class='toggleStatus'>...</div>");

  client.println("<div class='toggleSwitchWrap'>");
  client.println("<label class='switch'>");

  client.println("<input type='checkbox' onclick=\"window.location.href='/securetoggle'\">");

  client.println("<span class='slider'></span>");
  client.println("</label>");
  client.println("</div>");
  client.println("</div>");

  client.println("</div>");

  client.println("<div class='divider'></div>");

  /* NETWORK */
  client.println("<div class='sectionTitle'>شبکه</div>");
  client.println("<form action='/setnetwork'>");

  client.println("<div class='grid'>");

  client.println("<div class='inputGroup'>");
  client.println("<label>IP</label>");
  client.print("<input name='ip' value='");
  client.print(ip);
  client.println("'>");
  client.println("</div>");

  client.println("<div class='inputGroup'>");
  client.println("<label>Subnet</label>");
  client.print("<input name='subnet' value='");
  client.print(subnet);
  client.println("'>");
  client.println("</div>");

  client.println("<div class='inputGroup'>");
  client.println("<label>Gateway</label>");
  client.print("<input name='gateway' value='");
  client.print(gateway);
  client.println("'>");
  client.println("</div>");

  client.println("</div>");

  client.println("<div class='divider'></div>");

  /* ADMIN (کاملاً دست نخورده) */
  client.println("<div class='sectionTitle'>ادمین</div>");

  client.println("<div class='grid' style='grid-template-columns:1fr 1fr;'>");

  client.println("<div class='inputGroup'>");
  client.println("<label>نام کاربری</label>");
  client.println("<input type='text' name='user'>");
  client.println("</div>");

  client.println("<div class='inputGroup'>");
  client.println("<label>رمز عبور</label>");
  client.println("<input type='password' name='pass'>");
  client.println("</div>");

  client.println("</div>");

  client.println("<div style='height:15px;'></div>");

  client.println("<div class='grid' style='grid-template-columns:1fr 1fr 1fr;'>");

  client.println("<div class='inputGroup'>");
  client.println("<label>نام کاربری جدید</label>");
  client.println("<input type='text' name='newuser'>");
  client.println("</div>");

  client.println("<div class='inputGroup'>");
  client.println("<label>رمز عبور جدید</label>");
  client.println("<input type='password' name='newpass'>");
  client.println("</div>");

  client.println("<div class='inputGroup'>");
  client.println("<label>تکرار رمز عبور جدید</label>");
  client.println("<input type='password' name='confpass'>");
  client.println("</div>");

  client.println("</div>");

  client.println("<button class='saveBtn'>ذخیره</button>");
  client.println("<a class='saveBtn logBtn' style='display:inline-block;text-decoration:none;float:left' href='/logs'>&#1604;&#1575;&#1711;</a>");

  client.println("</form>");

  client.println(F("<script>(function(){var baseRtc=0,baseAt=0,busy=false,initialized=false,b=document.getElementById('clockBtn');function renderClock(){if(!baseRtc)return;var t=baseRtc+Math.floor((performance.now()-baseAt)/1000),d=new Date(t*1000);b.innerHTML=d.toLocaleDateString('fa-IR-u-ca-persian',{timeZone:'Asia/Tehran'})+'<br>'+d.toLocaleTimeString('fa-IR',{timeZone:'Asia/Tehran',hour:'2-digit',minute:'2-digit',second:'2-digit'})}function load(){if(busy)return;busy=true;fetch('/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(s){var c=document.querySelectorAll('.toggleInput input[type=checkbox]'),t=document.querySelectorAll('.toggleStatus'),n=document.querySelectorAll('.inputGroup input');c[0].checked=!!s.relay1;c[1].checked=!!s.relay2;c[2].checked=!!s.secure;t[0].textContent=s.relay1?'فعال':'غیرفعال';t[1].textContent=s.relay2?'فعال':'غیرفعال';t[2].textContent=s.secure?'فعال':'غیرفعال';if(!initialized){n[0].value=s.ip;n[1].value=s.subnet;n[2].value=s.gateway;initialized=true}if(Number(s.rtc_ready)&&Number(s.rtc_synced)&&Number(s.rtc)>0){baseRtc=Number(s.rtc);baseAt=performance.now();renderClock()}else{baseRtc=0;b.textContent='ساعت تنظیم نشده'}}).catch(function(){}).finally(function(){busy=false})}load();setInterval(load,5000);setInterval(renderClock,250)})();</script>"));
  client.println("</div></body></html>");
}

void renderLoginPage(Print &client) {
  client.print(F("<!doctype html><html lang='fa' dir='rtl'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>ورود</title>"));
  client.print(F("<style>body{margin:0;padding:0;background:#efeff2;font-family:'Ravi',Tahoma,sans-serif;direction:rtl;display:flex;justify-content:center;align-items:center;height:100vh}button,input{font-family:inherit}.card{width:320px;background:#fff;border-radius:22px;padding:25px;box-shadow:0 0 15px #0001;text-align:center}.logo{font-size:30px;font-weight:bold;color:#0d223d;margin-bottom:10px}.title{font-size:16px;font-weight:bold;color:#555;margin-bottom:20px}.inputGroup{position:relative;margin-top:12px}.inputGroup input{width:100%;padding:14px 10px;border:1px solid #ddd;border-radius:12px;font-size:15px;box-sizing:border-box;outline:none}.inputGroup label{position:absolute;top:-9px;right:12px;background:#fff;padding:0 6px;font-size:10px;color:#777;font-weight:bold}.btn{margin-top:20px;width:100%;background:#08233d;color:#fff;border:0;padding:12px;border-radius:10px;font-size:16px;font-weight:bold;cursor:pointer}.btn:hover{background:#0d2f52}</style></head><body>"));
  client.print(F("<div class='card'><div class='logo'>maxa</div><div class='title'>ورود به سیستم</div><form action='/login'><div class='inputGroup'><label>نام کاربری</label><input type='text' name='user'></div><div class='inputGroup'><label>رمز عبور</label><input type='password' name='pass'></div><button class='btn' type='submit'>ورود</button></form></div></body></html>"));
}

void renderRTCPage(Print &client) {
  client.print(F("<!doctype html><html lang='fa' dir='rtl'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>تنظیم ساعت</title>"));
  client.print(F("<style>body{margin:0;padding:12px;background:#efeff2;font-family:'Ravi',Tahoma,sans-serif}.card{max-width:620px;margin:auto;background:#fff;border-radius:18px;padding:18px;box-shadow:0 0 15px #0001}.top{display:flex;justify-content:space-between;align-items:center}.title{font-size:20px;font-weight:bold;color:#08233d}.back,.btn{display:inline-block;border-radius:9px;padding:10px 15px;font-size:14px;text-decoration:none;cursor:pointer}.back{border:1px solid #08233d;color:#08233d;background:#fff}.btn{border:0;background:#08233d;color:#fff}.current{margin:20px 0;padding:12px;border:1px solid #ddd;border-radius:12px;line-height:2;font-size:14px}.current span{direction:ltr;display:inline-block;font-family:'Ravi',Tahoma,sans-serif}.system{width:100%;margin-bottom:15px}.note{color:#777;font-size:12px}h3{font-size:16px;color:#333;margin:18px 0 8px}.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:8px}.grid input,select{width:100%;padding:10px;box-sizing:border-box;border:1px solid #ddd;border-radius:8px}button,input,select{font-family:inherit}form{margin:0 0 14px}form .btn{margin-top:10px;width:100%}</style></head><body>"));
  client.print(F("<div class='card'><div class='top'><a class='back' href='/'>بازگشت</a><div class='title'>تنظیم ساعت</div></div><div class='current'><div>UTC: <span id='utcNow'>---</span></div><div>شمسی: <span id='solarNow'>---</span></div></div><button class='btn system' type='button' onclick='readSystem()'>خواندن از سیستم</button><div class='note'>نوع زمان را انتخاب کن. در حالت تهران، تاریخ شمسی و ساعت ایران با کسر UTC+03:30 به UTC تبدیل می‌شود.</div><h3 id='manualTitle'>تنظیم دستی تهران (شمسی)</h3><form action='/setrtc'><select name='mode' id='mode' onchange='changeMode()'><option value='tehran' selected>تهران (شمسی)</option><option value='utc'>UTC (میلادی)</option></select><div class='grid'>"));
  client.print(F("<input type='number' id='y' name='y' min='1200' max='1600' placeholder='سال شمسی' required><input type='number' id='mo' name='mo' min='1' max='12' placeholder='ماه' required><input type='number' id='d' name='d' min='1' max='31' placeholder='روز' required><input type='number' id='h' name='h' min='0' max='23' placeholder='ساعت' required><input type='number' id='mi' name='mi' min='0' max='59' placeholder='دقیقه' required><input type='number' id='s' name='s' min='0' max='59' placeholder='ثانیه' required></div><button class='btn' type='submit'>ذخیره زمان</button></form>"));
  client.print(F("<script>(function(){var baseRtc=0,baseAt=0,busy=false;function fmt(t,solar){var d=new Date(Number(t)*1000);return solar?d.toLocaleString('fa-IR-u-ca-persian',{timeZone:'Asia/Tehran',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit'}):d.toISOString().slice(0,19).replace('T',' ')+' UTC'}function render(){if(!baseRtc)return;var t=baseRtc+Math.floor((performance.now()-baseAt)/1000);document.getElementById('utcNow').textContent=fmt(t,false);document.getElementById('solarNow').textContent=fmt(t,true)}function load(){if(busy)return;busy=true;fetch('/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(x){var t=Number(x.rtc);if(Number(x.rtc_ready)&&Number(x.rtc_synced)&&t>0){baseRtc=t;baseAt=performance.now();render()}else{baseRtc=0;var message=Number(x.rtc_ready)?'ساعت تنظیم نشده':'RTC آماده نیست';document.getElementById('utcNow').textContent=message;document.getElementById('solarNow').textContent=message}}).catch(function(){}).finally(function(){busy=false})}window.changeMode=function(){var t=document.getElementById('mode').value==='tehran',p=t?['سال شمسی','ماه','روز','ساعت','دقیقه','ثانیه']:['سال میلادی','ماه','روز','ساعت','دقیقه','ثانیه'];document.getElementById('manualTitle').textContent=t?'تنظیم دستی تهران (شمسی)':'تنظیم دستی UTC (میلادی)';var y=document.getElementById('y');y.min=t?'1200':'1970';y.max=t?'1600':'2100';['y','mo','d','h','mi','s'].forEach(function(id,i){document.getElementById(id).placeholder=p[i]})};window.readSystem=function(){fetch('/setrtc?ts='+Math.floor(Date.now()/1000)).then(function(r){if(r.ok)location.href='/';else alert('خطا در تنظیم ساعت')})};changeMode();load();setInterval(load,5000);setInterval(render,250)})();</script></div></body></html>"));
}

void renderPagedLogsPage(Print &client) {
  client.print(F("<!doctype html><html lang='fa' dir='rtl'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>&#1604;&#1575;&#1711; &#1585;&#1604;&#1607;&#8204;&#1607;&#1575;</title>"));
  client.print(F("<style>body{margin:0;padding:12px;background:#efeff2;font-family:'Ravi',Tahoma,sans-serif}.card{max-width:1000px;margin:12px auto;background:#fff;border-radius:18px;padding:18px;box-shadow:0 0 15px #0001}.top{display:flex;justify-content:space-between;align-items:flex-start;gap:12px}.deleteWrap{text-align:center}.title{font-size:20px;font-weight:bold;color:#08233d}.back,.action{padding:8px 12px;border:1px solid #08233d;border-radius:8px;color:#08233d;text-decoration:none;display:inline-block;background:#fff;cursor:pointer}.action.primary{background:#08233d;color:#fff}.action:disabled{opacity:.5;cursor:default}.count{margin-top:6px;white-space:nowrap}.note{color:#777;font-size:12px}.toolbar{display:flex;flex-wrap:wrap;gap:8px;margin:16px 0 8px}.status{min-height:20px;margin:8px 0;color:#555;font-size:13px}.tableWrap{overflow-x:auto}table{width:100%;min-width:960px;border-collapse:collapse}td,th{padding:7px;border-bottom:1px solid #ddd;text-align:center}th{background:#f7f8fa}.filters th{padding:4px}.filters input,.filters select{width:100%;box-sizing:border-box;padding:7px;border:1px solid #ddd;border-radius:7px;font-family:inherit}.source{white-space:nowrap;font-size:12px}.guid{direction:ltr;white-space:nowrap;font-family:monospace;font-size:12px}.utc{direction:ltr;white-space:nowrap;font-family:'Ravi',Tahoma,sans-serif;font-size:12px}.solar{white-space:nowrap;font-size:12px}.on{color:green;font-weight:bold}.off{color:red;font-weight:bold}.cycleTag{display:inline-block;margin-top:3px;padding:2px 5px;border-radius:5px;font-size:10px;font-weight:normal}.cycleTag.start{background:#e9f7ef;color:#116329}.cycleTag.end{background:#fff0f0;color:#9a2424}.cycleTag.open{background:#fff6d9;color:#755400}.cycleTag.missing{background:#f0f0f0;color:#666}.relay1{background:#fffaf4}.relay2{background:#f5f9ff}.empty{text-align:center;color:#777;padding:20px}button,input,select{font-family:inherit}.pageSize{display:flex;justify-content:center;align-items:center;gap:8px;margin:12px auto}.pageSize label{display:flex;align-items:center;gap:8px}.pageSize select{min-width:100px;padding:8px;border:1px solid #ddd;border-radius:8px;background:#fff}@media(max-width:600px){.card{margin:4px;padding:12px}.top{align-items:center}.title{font-size:17px}}</style></head><body>"));
  client.print(F("<main class='card'><div class='top'><a class='back' href='/'>&#1576;&#1575;&#1586;&#1711;&#1588;&#1578;</a><div class='title'>&#1604;&#1575;&#1711; &#1585;&#1604;&#1607;&#8204;&#1607;&#1575;</div><div class='deleteWrap'><a class='back' href='/clearlogs' onclick=\"return confirm('&#1581;&#1584;&#1601; &#1607;&#1605;&#1607; &#1604;&#1575;&#1711;&#8204;&#1607;&#1575;&#1567;')\">&#1581;&#1584;&#1601;</a><div class='note count' id='count'>&#1578;&#1593;&#1583;&#1575;&#1583; &#1604;&#1575;&#1711;: ---</div></div></div>"));
  client.print(F("<div class='note'>&#1588;&#1585;&#1608;&#1593; &#1576;&#1607; &#1705;&#1575;&#1585; - UTC: <span class='utc' id='startUtc'>?</span><br>&#1588;&#1605;&#1587;&#1740;: <span class='solar' id='startSolar'>?</span></div>"));
  client.print(F("<div class='toolbar'><button class='action primary' id='searchAll' type='button'>&#1580;&#1587;&#1578;&#8204;&#1608;&#1580;&#1608; &#1583;&#1585; &#1705;&#1604; &#1604;&#1575;&#1711;&#8204;&#1607;&#1575;</button><button class='action' id='refresh' type='button'>&#1576;&#1607;&#8204;&#1585;&#1608;&#1586;&#1585;&#1587;&#1575;&#1606;&#1740;</button><button class='action' id='clearFilters' type='button'>&#1662;&#1575;&#1705; &#1705;&#1585;&#1583;&#1606; &#1601;&#1740;&#1604;&#1578;&#1585;&#1607;&#1575;</button></div><div class='status' id='status' role='status'>&#1583;&#1585; &#1581;&#1575;&#1604; &#1583;&#1585;&#1740;&#1575;&#1601;&#1578; &#1604;&#1575;&#1711;&#8204;&#1607;&#1575;...</div>"));
  client.print(F("<div class='tableWrap'><table><thead><tr><th>&#1585;&#1604;&#1607;</th><th>&#1608;&#1590;&#1593;&#1740;&#1578;</th><th>&#1605;&#1606;&#1576;&#1593;</th><th>GUID</th><th>UTC</th><th>&#1588;&#1605;&#1587;&#1740;</th></tr><tr class='filters'><th><select id='filterRelay'><option value=''>&#1607;&#1605;&#1607;</option><option value='1'>1</option><option value='2'>2</option></select></th><th><select id='filterState'><option value=''>&#1607;&#1605;&#1607;</option><option value='1'>&#1585;&#1608;&#1588;&#1606;</option><option value='0'>&#1582;&#1575;&#1605;&#1608;&#1588;</option></select></th><th><input id='filterSource' type='search' placeholder='&#1580;&#1587;&#1578;&#1580;&#1608;&#1740; &#1605;&#1606;&#1576;&#1593; / IP'></th><th><input id='filterGuid' type='search' dir='ltr' placeholder='GUID'></th><th><input id='filterUtc' type='search' dir='ltr' placeholder='YYYY-MM-DD'></th><th><input id='filterSolar' type='search' placeholder='&#1578;&#1575;&#1585;&#1740;&#1582; &#1588;&#1605;&#1587;&#1740;'></th></tr></thead><tbody id='rows'></tbody></table></div><div class='pageSize'><label for='pageSize'>&#1578;&#1593;&#1583;&#1575;&#1583; &#1604;&#1575;&#1711; <select id='pageSize' aria-label='&#1578;&#1593;&#1583;&#1575;&#1583; &#1604;&#1575;&#1711;'><option value='20' selected>20</option><option value='100'>100</option><option value='500'>500</option><option value='1000'>1000</option><option value='2000'>2000</option></select></label></div></main>"));
  client.print(F("<script>(function(){var PAGE_SIZE=20,items=[],snapshot=null,generation=null,busy=false,cyclesDirty=true;var rows=document.getElementById('rows'),status=document.getElementById('status'),searchButton=document.getElementById('searchAll'),refreshButton=document.getElementById('refresh'),countLabel=document.getElementById('count'),pageSizeSelect=document.getElementById('pageSize');var labels={on:'\\u0631\\u0648\\u0634\\u0646',off:'\\u062e\\u0627\\u0645\\u0648\\u0634',remote:'\\u062f\\u06a9\\u0645\\u0647 \\u0631\\u06cc\\u0645\\u0648\\u062a',web:'\\u0645\\u0646\\u0648\\u06cc \\u0648\\u0628',startup:'\\u0631\\u0648\\u0634\\u0646 \\u0634\\u062f\\u0646',physical:'\\u0645\\u0646\\u0648\\u06cc \\u0641\\u06cc\\u0632\\u06cc\\u06a9\\u06cc',unknown:'\\u0646\\u0627\\u0645\\u0634\\u062e\\u0635',start:'\\u0634\\u0631\\u0648\\u0639',end:'\\u067e\\u0627\\u06cc\\u0627\\u0646',period:'\\u062f\\u0648\\u0631\\u0647',stillActive:'\\u0641\\u0639\\u0627\\u0644 \\u0645\\u0627\\u0646\\u062f\\u0647',noOff:'\\u063a\\u06cc\\u0631\\u0641\\u0639\\u0627\\u0644\\u200c\\u0633\\u0627\\u0632\\u06cc \\u062b\\u0628\\u062a \\u0646\\u0634\\u062f\\u0647',olderStart:'\\u0634\\u0631\\u0648\\u0639 \\u062f\\u0631 \\u0644\\u0627\\u06af\\u200c\\u0647\\u0627\\u06cc \\u0642\\u062f\\u06cc\\u0645\\u200c\\u062a\\u0631',missingStart:'\\u0634\\u0631\\u0648\\u0639 \\u062b\\u0628\\u062a \\u0646\\u0634\\u062f\\u0647',loaded:'\\u062f\\u0631\\u06cc\\u0627\\u0641\\u062a \\u0634\\u062f\\u0647: ',results:'\\u0646\\u062a\\u0627\\u06cc\\u062c \\u0645\\u0637\\u0627\\u0628\\u0642: ',of:' \\u0627\\u0632 ',older:' \\u0631\\u06a9\\u0648\\u0631\\u062f \\u062f\\u06cc\\u06af\\u0631 \\u0628\\u0627\\u0642\\u06cc \\u0645\\u0627\\u0646\\u062f\\u0647. \\u0628\\u0631\\u0627\\u06cc \\u062c\\u0633\\u062a\\u200c\\u0648\\u062c\\u0648\\u06cc \\u06a9\\u0627\\u0645\\u0644\\u060c \\u062f\\u06a9\\u0645\\u0647 \\u00ab\\u062c\\u0633\\u062a\\u200c\\u0648\\u062c\\u0648 \\u062f\u0631 \\u06a9\\u0644 \\u0644\\u0627\\u06af\\u200c\\u0647\\u0627\\u00bb \\u0631\\u0627 \\u0628\\u0632\\u0646\\u06cc\\u062f.',noMatch:'\\u0645\\u0648\\u0631\\u062f\\u06cc \\u067e\\u06cc\\u062f\\u0627 \\u0646\\u0634\\u062f.',empty:'\\u0647\\u0646\\u0648\\u0632 \\u0644\\u0627\\u06af\\u06cc \\u062b\\u0628\\u062a \\u0646\\u0634\\u062f\\u0647.',loading:'\\u062f\\u0631 \\u062d\\u0627\\u0644 \\u062f\\u0631\\u06cc\\u0627\\u0641\\u062a...',searching:'\\u062f\\u0631 \\u062d\\u0627\\u0644 \\u062c\\u0633\\u062a\\u200c\\u0648\\u062c\\u0648 \\u062f\\u0631 \\u06a9\\u0644 \\u0644\\u0627\\u06af\\u200c\\u0647\\u0627: ',error:'\\u062e\\u0637\\u0627 \\u062f\\u0631 \\u062f\\u0631\\u06cc\\u0627\\u0641\\u062a \\u0644\\u0627\\u06af\\u200c\\u0647\\u0627.',changed:'\\u0644\\u0627\\u06af\\u200c\\u0647\\u0627 \\u062a\\u063a\\u06cc\\u06cc\\u0631 \\u06a9\\u0631\\u062f\\u0646\\u062f\\u061b \\u0641\\u0647\\u0631\\u0633\\u062a \\u0628\\u0647\\u200c\\u0631\\u0648\\u0632 \\u0634\\u062f.'};function fa(n){return Number(n||0).toLocaleString('fa-IR')}function fmt(t,solar){var d=new Date(Number(t)*1000);return solar?d.toLocaleString('fa-IR-u-ca-persian',{timeZone:'Asia/Tehran',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit'}):d.toISOString().slice(0,19).replace('T',' ')+' UTC'}function source(x){var names={1:'URL',2:labels.remote,3:labels.web,4:labels.startup,5:labels.physical};var n=names[Number(x.src)]||labels.unknown;return x.ip?n+' - '+x.ip:n}function display(x){if(x._display)return x._display;var src=source(x),guid=String(x.guid||'NO GUID'),utc=fmt(x.ts,false),solar=fmt(x.ts,true),d={relay:String(x.relay),state:x.state?labels.on:labels.off,stateValue:String(x.state?1:0),source:src,sourceNorm:normalizeText(src),guid:guid,guidNorm:normalizeText(guid),utc:utc,utcNorm:normalizeText(utc),solar:solar,solarNorm:normalizeText(solar)};x._display=d;return d}function buildCycles(){if(!cyclesDirty)return;cyclesDirty=false;items.forEach(function(x){x.cycleFlag='';x.cycleId=0});var ordered=items.slice().sort(function(a,b){return Number(a.id)-Number(b.id)}),open={1:null,2:null};ordered.forEach(function(x){var r=Number(x.relay);if(r!==1&&r!==2)return;if(Number(x.state)){if(open[r])open[r].cycleFlag='unclosed';x.cycleFlag='open';x.cycleId=Number(x.id);open[r]=x}else if(open[r]){var start=open[r],pairId=Number(start.id);start.cycleFlag='pairedStart';start.cycleId=pairId;x.cycleFlag='pairedEnd';x.cycleId=pairId;open[r]=null}else{x.cycleFlag=items.length<snapshot?'older':'missing'}});[1,2].forEach(function(r){if(open[r]){open[r].cycleFlag='open';open[r].cycleId=Number(open[r].id)}})}function cycleText(x){if(x.cycleFlag==='pairedStart')return labels.start+' '+labels.period+' #'+fa(x.cycleId);if(x.cycleFlag==='pairedEnd')return labels.end+' '+labels.period+' #'+fa(x.cycleId);if(x.cycleFlag==='open')return labels.start+' '+labels.period+' #'+fa(x.cycleId)+' · '+labels.stillActive;if(x.cycleFlag==='unclosed')return labels.start+' '+labels.period+' #'+fa(x.cycleId)+' · '+labels.noOff;if(x.cycleFlag==='older')return labels.olderStart;if(x.cycleFlag==='missing')return labels.missingStart;return ''}function normalizeText(v){return String(v||'').trim().toLocaleLowerCase().replace(/[\\u06f0-\\u06f9]/g,function(c){return String(c.charCodeAt(0)-0x06f0)}).replace(/[\\u0660-\\u0669]/g,function(c){return String(c.charCodeAt(0)-0x0660)})}function normalized(id){return normalizeText(document.getElementById(id).value)}function hasFilters(f){return !!(f.relay||f.state||f.source||f.guid||f.utc||f.solar)}function matches(x,f){var d=display(x);return(!f.relay||d.relay===f.relay)&&(!f.state||d.stateValue===f.state)&&d.sourceNorm.indexOf(f.source)>=0&&d.guidNorm.indexOf(f.guid)>=0&&d.utcNorm.indexOf(f.utc)>=0&&d.solarNorm.indexOf(f.solar)>=0}function render(){buildCycles();var f={relay:normalized('filterRelay'),state:normalized('filterState'),source:normalized('filterSource'),guid:normalized('filterGuid'),utc:normalized('filterUtc'),solar:normalized('filterSolar')},found=items.filter(function(x){return matches(x,f)});rows.textContent='';if(!found.length){var tr=document.createElement('tr'),td=document.createElement('td');td.colSpan=6;td.className='empty';td.textContent=items.length?labels.noMatch:labels.empty;tr.appendChild(td);rows.appendChild(tr)}else{found.forEach(function(x){var d=display(x),tr=document.createElement('tr');tr.className=x.relay==1?'relay1':'relay2';var vals=[d.relay,d.state,d.source,d.guid,d.utc,d.solar];vals.forEach(function(v,i){var td=document.createElement('td');td.textContent=v;if(i===1){td.className=x.state?'on':'off';var flag=cycleText(x);if(flag){var badge=document.createElement('small');badge.className='cycleTag '+(x.cycleFlag==='pairedStart'?'start':x.cycleFlag==='pairedEnd'?'end':x.cycleFlag==='open'?'open':'missing');badge.textContent=flag;td.appendChild(document.createElement('br'));td.appendChild(badge)}}if(i===2)td.classList.add('source');if(i===3)td.classList.add('guid');if(i===4)td.classList.add('utc');if(i===5)td.classList.add('solar');tr.appendChild(td)});rows.appendChild(tr)})}status.textContent=(hasFilters(f)?labels.results:labels.loaded)+fa(found.length)+labels.of+fa(items.length)+(items.length<snapshot?' | '+labels.older:'');if(snapshot===0)status.textContent=labels.empty;pageSizeSelect.disabled=busy;searchButton.disabled=busy||snapshot===null||items.length>=snapshot;refreshButton.disabled=busy;document.getElementById('clearFilters').disabled=busy;countLabel.textContent='\\u062a\\u0639\\u062f\\u0627\\u062f \\u0644\\u0627\\u06af: '+fa(snapshot)+' \\u0627\\u0632 \\u06f2\\u06f0\\u06f0\\u06f0'}async function fetchPage(offset,limit){var requestLimit=Number(limit||PAGE_SIZE);var url='/logsdata?offset='+offset+'&limit='+requestLimit;if(snapshot!==null)url+='&snapshot='+snapshot+'&generation='+generation;var response=await fetch(url,{cache:'no-store'});if(response.status===409)return false;if(!response.ok)throw new Error('HTTP '+response.status);var data=await response.json();if(snapshot===null){snapshot=Number(data.snapshot||0);generation=Number(data.generation||0);var start=Number(data.start||0);document.getElementById('startUtc').textContent=start?fmt(start,false):'?';document.getElementById('startSolar').textContent=start?fmt(start,true):'?'}var added=data.items||[];if(added.length)cyclesDirty=true;added.forEach(function(x){items.push(x)});return added.length}async function restart(){items=[];snapshot=null;generation=null;return await fetchPage(0)}async function searchAll(){if(busy||snapshot===null)return;busy=true;pageSizeSelect.disabled=true;PAGE_SIZE=2000;pageSizeSelect.value='2000';try{var restarted=false;while(items.length<snapshot){status.textContent=labels.searching+fa(items.length)+' / '+fa(snapshot);var before=items.length;if(before)await new Promise(function(resolve){setTimeout(resolve,20)});var added=await fetchPage(items.length,Math.min(100,snapshot-items.length));if(added===false){if(restarted)throw new Error('log generation changed twice');restarted=true;await restart();continue}if(!added||items.length===before)throw new Error('no progress')}}catch(e){busy=false;render();status.textContent=labels.error;return}busy=false;render()}async function refresh(){if(busy)return;busy=true;pageSizeSelect.disabled=true;items=[];snapshot=null;generation=null;status.textContent=labels.loading;try{await fetchPage(0)}catch(e){busy=false;render();status.textContent=labels.error;return}busy=false;render()}document.getElementById('filterRelay').addEventListener('change',render);document.getElementById('filterState').addEventListener('change',render);['filterSource','filterGuid','filterUtc','filterSolar'].forEach(function(id){document.getElementById(id).addEventListener('input',render)});document.getElementById('clearFilters').addEventListener('click',function(){['filterRelay','filterState','filterSource','filterGuid','filterUtc','filterSolar'].forEach(function(id){document.getElementById(id).value=''});render()});pageSizeSelect.addEventListener('change',function(){if(busy)return;PAGE_SIZE=Number(pageSizeSelect.value)||20;refresh()});searchButton.addEventListener('click',searchAll);refreshButton.addEventListener('click',refresh);refresh()})();</script></body></html>"));
}

void renderWebAsset(uint8_t page, Print &client) {
  if (page == W25_PAGE_HOME) renderHomePageBody(client);
  else if (page == W25_PAGE_LOGIN) renderLoginPage(client);
  else if (page == W25_PAGE_RTC) renderRTCPage(client);
  else if (page == W25_PAGE_LOGS) renderPagedLogsPage(client);
}

class W25CountStream : public Print {
public:
  uint32_t total = 0;
  size_t write(uint8_t) override {
    total++;
    return 1;
  }
};

bool w25WriteBytes(uint32_t address, const uint8_t *data, uint32_t length);

class W25WriteStream : public Print {
public:
  W25WriteStream(uint32_t startAddress) : address(startAddress) {}

  size_t write(uint8_t value) override {
    if (!good) return 0;
    buffer[buffered++] = value;
    length++;
    if (buffered == sizeof(buffer)) good = flushBuffer();
    return 1;
  }

  bool finish() {
    return good && flushBuffer();
  }

  uint32_t length = 0;

private:
  bool flushBuffer() {
    if (!buffered) return true;
    bool result = w25WriteBytes(address, buffer, buffered);
    if (result) {
      address += buffered;
      buffered = 0;
    }
    return result;
  }

  uint32_t address;
  uint8_t buffer[128];
  uint16_t buffered = 0;
  bool good = true;
};

uint32_t w25ReadJedecId() {
  uint32_t id=0;
  w25SPI->beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));
  digitalWrite(W25_CS,LOW); w25SPI->transfer(0x9F);
  id|=(uint32_t)w25SPI->transfer(0)<<16;
  id|=(uint32_t)w25SPI->transfer(0)<<8;
  id|=w25SPI->transfer(0); digitalWrite(W25_CS,HIGH);
  w25SPI->endTransaction(); return id;
}

uint8_t w25ReadStatus(){uint8_t s;w25SPI->beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));digitalWrite(W25_CS,LOW);w25SPI->transfer(5);s=w25SPI->transfer(0);digitalWrite(W25_CS,HIGH);w25SPI->endTransaction();return s;}
bool w25WaitReady(unsigned long t){unsigned long s=millis();while(w25ReadStatus()&1){if(millis()-s>=t)return false;delay(1);}return true;}
void w25WriteEnable(){w25SPI->beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));digitalWrite(W25_CS,LOW);w25SPI->transfer(6);digitalWrite(W25_CS,HIGH);w25SPI->endTransaction();}
bool w25EraseSector(uint32_t a){a&=0xFFFFF000UL;w25WriteEnable();w25SPI->beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));digitalWrite(W25_CS,LOW);w25SPI->transfer(0x20);w25SPI->transfer(a>>16);w25SPI->transfer(a>>8);w25SPI->transfer(a);digitalWrite(W25_CS,HIGH);w25SPI->endTransaction();return w25WaitReady(3000);}
bool w25PageProgram(uint32_t a,const uint8_t*d,uint16_t n){if(!n||n>256||((a&255)+n)>256)return false;w25WriteEnable();w25SPI->beginTransaction(SPISettings(8000000,MSBFIRST,SPI_MODE0));digitalWrite(W25_CS,LOW);w25SPI->transfer(2);w25SPI->transfer(a>>16);w25SPI->transfer(a>>8);w25SPI->transfer(a);for(uint16_t i=0;i<n;i++)w25SPI->transfer(d[i]);digitalWrite(W25_CS,HIGH);w25SPI->endTransaction();return w25WaitReady(1000);}
bool w25WriteBytes(uint32_t a,const uint8_t*d,uint32_t n){while(n){uint16_t p=256-(a&255),c=n<p?(uint16_t)n:p;if(!w25PageProgram(a,d,c))return false;a+=c;d+=c;n-=c;}return true;}

IPAddress readStoredIP(int address) {
  return IPAddress(EEPROM.read(address), EEPROM.read(address + 1),
                   EEPROM.read(address + 2), EEPROM.read(address + 3));
}

uint32_t alignWebSector(uint32_t address) {
  return (address + 0x0FFFUL) & ~0x0FFFUL;
}

bool writeWeb(){
  W25WebHeader h = {};
  h.magic = W25_WEB_MAGIC;
  h.version = W25_WEB_VERSION;
  h.count = W25_WEB_ASSET_COUNT;
  webBytes = 0;

  uint32_t nextAddress = W25_WEB_DATA_ADDR;
  for (uint8_t page = 0; page < W25_WEB_ASSET_COUNT; page++) {
    W25CountStream counter;
    renderWebAsset(page, counter);
    if (counter.total == 0) return false;
    h.assets[page].address = nextAddress;
    h.assets[page].length = counter.total;
    webBytes += counter.total;
    nextAddress = alignWebSector(nextAddress + counter.total);
  }

  if (nextAddress > W25_WEB_DATA_ADDR + W25_WEB_MAX_LENGTH) return false;
  if(!w25EraseSector(W25_WEB_HEADER_ADDR))return false;
  for(uint32_t a=W25_WEB_DATA_ADDR;a<nextAddress;a+=0x1000UL)
    if(!w25EraseSector(a))return false;

  for (uint8_t page = 0; page < W25_WEB_ASSET_COUNT; page++) {
    W25WriteStream writer(h.assets[page].address);
    renderWebAsset(page, writer);
    if(!writer.finish() || writer.length != h.assets[page].length)return false;
  }
  return w25WriteBytes(W25_WEB_HEADER_ADDR,(const uint8_t*)&h,sizeof(h));
}

void setup(){
  Serial1.begin(115200);delay(300);Serial1.println("WRITE W25 START");
  ip=readStoredIP(0);subnet=readStoredIP(4);gateway=readStoredIP(8);
  pinMode(W25_CS,OUTPUT);digitalWrite(W25_CS,HIGH);
  w25SPI=new SPIClass(W25_MOSI,W25_MISO,W25_SCK);
  if(!w25SPI){Serial1.println("W25 SPI ALLOC FAILED");return;}
  w25SPI->begin();delay(2);w25JedecId=w25ReadJedecId();
  w25Ready=w25JedecId!=0&&w25JedecId!=0xFFFFFFUL;
  Serial1.print("W25 JEDEC ID: 0x");Serial1.println(w25JedecId,HEX);
  if(!w25Ready){Serial1.println("W25 NOT FOUND");return;}
  Serial1.println("W25 WRITE WEB");
  bool ok=writeWeb();Serial1.println(ok?"W25 WEB READY":"W25 WEB WRITE FAIL");
  if (ok) {
    Serial1.println("WRITE TO W25 DONE");
  }
  Serial1.print("WEB BYTES=");Serial1.println(webBytes);
}

void loop(){
  static unsigned long lastReport = 0;
  if (millis() - lastReport >= 2000) {
    lastReport = millis();
    Serial1.println("W25 WRITER RUNNING");
  }
}
