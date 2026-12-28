// Run the shipped inline script without loading WebView2 or a user's storage.
const assert = require('node:assert/strict')
const { test } = require('node:test')
const fs = require('node:fs')
const vm = require('node:vm')
const source = fs.readFileSync(__dirname + '/office.html', 'utf8').split('<script>')[1].split('</script>')[0]
const items = {token:'sample', items:[{id:'x', text:'甲', version:1}, {id:'y', text:'乙', version:1}]}

async function start({legacy=false, enabled=true}={}) {
  let receive
  const posts=[], elements=new Map(), events={}, selections=[]
  function element(name) {
    if (!elements.has(name)) elements.set(name, {
      dataset:{}, style:{setProperty(){}}, value:'', hidden:true, innerHTML:'',
      classList:{add(){}, remove(){}, toggle(){}, contains(){return false}},
      replaceChildren(){}, addEventListener(){}, focus(){}, getAttribute(){return null}, setAttribute(){}
    })
    return elements.get(name)
  }
  const bridge={postMessage:m=>posts.push(m), addEventListener:(_,fn)=>receive=fn}
  const ctx=vm.createContext({
    window:{chrome:{webview:bridge}},
    document:{querySelector:element, querySelectorAll:s=>s==='[data-pick]:checked'?selections:[],
      addEventListener(k,fn){events[k]=fn}},
    localStorage:{getItem:()=>null,setItem(){}},
    setTimeout:()=>1,clearTimeout(){},requestAnimationFrame:()=>1,cancelAnimationFrame(){}
  })
  const run=s=>vm.runInContext(s,ctx)
  const send=data=>receive({data})
  const by=k=>posts.filter(i=>i.type===k)
  const reply=async (type,data,error)=>{
    const request=by(type).at(-1)
    assert.ok(request,'Missing '+type)
    send({type:'memory.result',requestId:request.requestId,ok:!error,error,data,revision:1})
    await new Promise(setImmediate)
  }
  run(source)
  if(!legacy){
    send({type:'office.capabilities',memory:1,companion:1,pageId:'pg'})
    send({type:'companion.init',settings:{enabled:false}})
    await reply('memory.settings',{enabled,available:true})
  }
  send({type:'model.config',configVersion:1,config:{base:'https://example.invalid',model:'model-A'}})
  return {run,by,send,reply,element,events,selections}
}

test('capability handshake restores settings, legacy entry stays hidden',async()=>{
  const old=await start({legacy:true})
  assert.equal(old.run('settings().includes("记忆管理")'),false)
  const p=await start()
  assert.equal(p.run('memoryOn()'),true)
  p.run("go('memory')")
  await p.reply('memory.list',{items:[],total:0,next:null})
  p.run("render()")
  assert.equal(p.by('memory.list').length,1)
  assert.equal(p.run('Object.keys(memWait).length'),0)
})

test('disabled store retains local read and delete controls',async()=>{
  const p=await start({enabled:false})
  p.run("go('memory')")
  await p.reply('memory.list',{items:items.items,total:2,next:null})
  assert.match(p.element('#page').innerHTML,/清空全部/)
  p.run("trigger('memOpen:x')")
  await p.reply('memory.get',{item:items.items[0]})
  assert.match(p.element('#page').innerHTML,/memDelete/)
  assert.doesNotMatch(p.element('#page').innerHTML,/memSave/)
})

test('local memory commands never go to chat and do not intercept translation',async()=>{
  const p=await start()
  p.run("go('ai');ai.input='旺仔记得什么？';sendAI()")
  assert.equal(p.run('page'),'memory')
  p.run("go('home');draft='旺仔记得什么';quickSubmit()")
  assert.equal(p.run('page'),'memory')
  assert.equal(p.by('ai.send').length,0)
  p.run("launchAI('translate','记住：请阅读',true)")
  assert.equal(p.by('ai.send').length,1)
  assert.equal(p.by('memory.preview').length,0)
})

test('preview failure requires explicit opt-out',async()=>{
  const p=await start()
  p.run("launchAI('chat','测试',true)")
  await p.reply('memory.preview',null,{code:'unavailable',text:'故障'})
  assert.equal(p.by('ai.send').length,0)
  assert.equal(p.run('ai.input'),'测试')
  p.run("trigger('memSendPlain')")
  assert.equal(p.by('ai.send').length,1)
  assert.equal(p.by('ai.send')[0].memoryContext,undefined)
})

for (const action of ['memSend','memSendPlain','memCancelPreview']) {
  test('project choice preserves pending question for '+action, async()=>{
    const p=await start()
    p.run("launchAI('chat','测试项目',true)")
    await p.reply('memory.preview',{chooseProject:['甲','乙']})
    p.run("trigger('memProject:甲')")
    assert.equal(p.by('memory.preview')[1].project,'甲')
    await p.reply('memory.preview',items)
    p.events.input({target:{dataset:{preview:'1'},checked:false}})
    p.run("trigger('"+action+"')")
    const sent=p.by('ai.send')
    assert.equal(sent.length,action==='memCancelPreview'?0:1)
    if(action==='memSend'){
      assert.deepEqual(Array.from(sent[0].memoryContext.selected,x=>x.id),['x'])
      p.send({type:'ai.delta',id:sent[0].id,text:'模拟回复'})
      p.send({type:'ai.done',id:sent[0].id})
      p.run("ai.input='继续';sendAI()")
      await p.reply('memory.preview',{items:[]})
      assert.equal(p.by('ai.send').length,1)
      p.run("trigger('memSendPlain')")
      assert.equal(p.by('ai.send')[1].messages.length,2)
      assert.equal(p.by('ai.send')[1].memoryContext,undefined)
    }
  })
}

test('manual selection uses a fresh preview',async()=>{
  const p=await start()
  p.run("launchAI('chat','测试');trigger('memPick')")
  await p.reply('memory.list',items)
  p.selections.push({dataset:{pick:'x'}})
  p.run("trigger('memPickGo')")
  assert.equal(p.by('memory.preview')[0].manual[0],'x')
  await p.reply('memory.preview',{token:'chosen',items:items.items.slice(0,1)})
  p.run("trigger('memSend')")
  assert.equal(p.by('ai.send')[0].memoryContext.previewToken,'chosen')
})

for(const change of ['model','chat','input','late']) {
  test('stale preview discarded after '+change,async()=>{
    const p=await start()
    p.run("launchAI('chat','旧问题',true)")
    if(change!=='late')await p.reply('memory.preview',items)
    if(change==='model')p.send({type:'model.config',saved:true,configVersion:2,config:{base:'https://new.invalid',model:'model-B'}})
    else if(change==='input')p.events.input({target:{id:'prompt',value:'新问题',dataset:{}}})
    else p.run("trigger('newChat')")
    if(change==='late')await p.reply('memory.preview',{items:[]})
    p.run("trigger('memSend');trigger('memSendPlain')")
    assert.equal(p.run('preview'),null)
    assert.equal(p.by('ai.send').length,0)
  })
}

test('progress count requires consent and paused rules can be resumed',async()=>{
  const p=await start()
  p.run("D.tasks.push({title:'样本',done:true,completedAtUtc:new Date().toISOString()})")
  for(const progress of [false,true,false]){
    p.send({type:'companion.init',settings:{enabled:true,progress,pausedRules:[{rule:'break',untilUtc:new Date().toISOString()}]}})
    const snap=p.by('companion.snapshot').at(-1)
    assert.equal('completedToday' in snap,progress)
    if(progress)assert.equal(snap.completedToday,1)
    assert.equal(JSON.stringify(snap).includes('样本'),false)
  }
  p.run("go('companion')")
  assert.match(p.element('#page').innerHTML,/compResumeRule:break/)
  p.run("trigger('compResumeRule:break')")
  assert.equal(p.by('companion.configure')[0].resumeRule,'break')
})
