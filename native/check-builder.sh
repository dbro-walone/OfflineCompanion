#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
# Test the same standalone file we ship, in a disposable local Chrome profile.
cat > "$tmp/fixture.js" <<'EOF_JS'
const el=id=>document.getElementById(id); const finish=arguments[arguments.length-1];
(async()=>{
 try {
  const setImage=async (key,size)=>{
   const canvas=document.createElement('canvas');
   canvas.width=canvas.height=size;
   const data=new DataTransfer();
   const blob=await new Promise(resolve=>canvas.toBlob(resolve));
   data.items.add(new File([blob],"fixture.png",{type:"image/png"}));
   el(key).files=data.files;
   await el(key).onchange();
  };
  el('rig').value='ninja';el('rig').onchange();
  el('title').value='CI';
  await setImage('jacket',513);
  if(!el('export').disabled) throw Error('Oversized layer accepted');
  await setImage('jacket',64);
  await setImage('helmet',128);
  let saved;
  URL.createObjectURL=b=>{saved=b;return 'blob:fixture'};
  HTMLAnchorElement.prototype.click=function(){if(this.download!=='CI.kurocat')throw Error('Bad name')};
  el('export').click();
  const content=await saved.text(),doc=JSON.parse(content);
  if(doc.renderStyle!=='ninja'||!doc.partTextures.helmet||!doc.partTextures.jacket)throw Error('Missing layers');
  finish({content});
 }catch(e){finish({error:String(e)})}
})();
EOF_JS
# Wait for decoding and Blob export, not just the initial document load.
python3 - "$tmp" <<'EOF_PY'
from pathlib import Path
import json, subprocess, sys, time, urllib.request
tmp=Path(sys.argv[1])
driver=subprocess.Popen(['chromedriver','--port=9537'])
def request(path,payload):
    body=json.dumps(payload).encode()
    req=urllib.request.Request('http://127.0.0.1:9537/session'+path,body,{'Content-Type':'application/json'})
    return json.load(urllib.request.urlopen(req,timeout=35))['value']
try:
    options={'args':['--headless','--disable-background-networking','--disable-gpu','--user-data-dir='+str(tmp/'profile')]}
    for _ in range(40):
        try:
            session=request('',{'capabilities':{'alwaysMatch':{'browserName':'chrome','goog:chromeOptions':options}}})
            break
        except urllib.error.HTTPError as err:
            raise RuntimeError(err.read())
        except urllib.error.URLError:
            time.sleep(.1)
    else: raise RuntimeError('ChromeDriver failed to start')
    sid='/'+session['sessionId']
    request(sid+'/url',{'url':Path('Roles/RoleBuilder.html').resolve().as_uri()})
    result=request(sid+'/execute/async',{'script':(tmp/'fixture.js').read_text(),'args':[]})
    if 'error' in result: raise RuntimeError(result['error'])
    (tmp/'role.kurocat').write_text(result['content'])
finally:
    driver.terminate()
    driver.wait(timeout=10)
EOF_PY
cat > "$tmp/check.cpp" <<'EOF_CPP'
#include "SkinSpec.hpp"
#include <cassert>
int main(int argc, char** argv) {
    SkinSpec s;
    std::string error;
    assert(argc==2 && SkinSpec::loadFile(argv[1],s,error));
    assert(s.renderStyle==SkinRenderStyle::Ninja && s.name=="CI");
    assert(s.partTexture("helmet")->pixelWidth==128);
    assert(s.partTexture("jacket")->pixelHeight==64);
}
EOF_CPP
c++ -std=c++17 -I kurocat/shared "$tmp/check.cpp" -o "$tmp/check"
"$tmp/check" "$tmp/role.kurocat"
echo "PASS: offline builder export and native role parser"
