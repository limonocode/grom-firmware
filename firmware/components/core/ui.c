#include "ui.h"

const char gb_setup_page[] =
    "<!doctype html><html lang='" GB_LANGUAGE "'><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width, initial-scale=1'>"
    "<title>" GB_PORTAL_TITLE "</title>"
    "<style>body{margin:0 auto;padding:10vh 24px;max-width:380px;color:#0a1934;"
    "font:17px/1.45 system-ui,sans-serif;background:linear-gradient(#bcdeff,#f9faf3) fixed}"
    "h1{font-size:30px;line-height:1.15}input,button{box-sizing:border-box;display:block;"
    "font:inherit;width:100%;margin:6px 0 20px;border:1px solid #6f859c;padding:11px 14px;"
    "border-radius:11px}button{background:#0b285a;color:white;font-weight:bold}</style>"
    "<h1>" GB_PORTAL_TITLE "</h1><p>" GB_PORTAL_TIP "</p>"
    "<form id=f method=post autocomplete=off>"
    "<label>" GB_PORTAL_SSID "<input name=ssid required maxlength=32 autocapitalize=none></label>"
    "<label>" GB_PORTAL_PASSWORD "<input type=password name=password required minlength=8 maxlength=63></label>"
    "<label>" GB_PORTAL_OTA "<input type=url name=ota required maxlength=191 placeholder='https://host/xiaozhi/ota/'></label>"
    "<button>" GB_PORTAL_SAVE "</button></form><p id=result role=status></p>"
    "<script>const f=document.querySelector('#f'),msg=document.querySelector('#result');"
    "f.onsubmit=async e=>{e.preventDefault();try{let r=await fetch('/',{method:'POST',"
    "headers:{'Content-Type':'application/json'},body:JSON.stringify(Object.fromEntries(new FormData(f)))});"
    "msg.textContent=await r.text()}catch{msg.textContent='" GB_PORTAL_OFFLINE "'}}</script></html>";

#include "screen.h"
#include <string.h>

const char *gb_skin_name(gb_skin_t skin)
{
    static const char *names[] = {"sky","web2000","web3010"};
    return names[(unsigned)skin<GB_SKIN_COUNT ? skin : GB_SKY];
}

bool gb_skin_parse(const char *name, gb_skin_t *out)
{
    if (!name || !out) return false;
    for (unsigned i=0;i<GB_SKIN_COUNT;++i) {
        if (!strcmp(name,gb_skin_name(i))) {
            *out=(gb_skin_t)i;
            return true;
        }
    }
    return false;
}
