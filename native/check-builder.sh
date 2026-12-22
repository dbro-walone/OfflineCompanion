#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
# Test the same standalone file we ship, in a disposable local Chrome profile.
sed 's|</html>||' Roles/RoleBuilder.html > "$tmp/check.html"
cat >> "$tmp/check.html" <<'EOF_JS'
<script>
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
  document.body.textContent='RESULT'+btoa(content)+'ENDRESULT';
 }catch(e){document.body.textContent='ERROR '+e}
})();
</script></html>
EOF_JS
google-chrome --headless --disable-background-networking --disable-gpu --user-data-dir="$tmp/profile" \
  --virtual-time-budget=5000 --dump-dom "file://$tmp/check.html" > "$tmp/out.html" 2>"$tmp/log" || { tail "$tmp/log";exit 1; }
sed -n 's|.*<body>RESULT\([a-zA-Z0-9+/=]*\)ENDRESULT</body>.*|\1|p' "$tmp/out.html" | base64 -d > "$tmp/role.kurocat"
if [[ ! -s "$tmp/role.kurocat" ]]; then tail -c 400 "$tmp/out.html"; exit 1; fi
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
