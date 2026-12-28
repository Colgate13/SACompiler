(function(){
'use strict';
const $=(s,r=document)=>r.querySelector(s), $$=(s,r=document)=>[...r.querySelectorAll(s)];
const LS='sac-handbook:';
const store={get:k=>{try{return JSON.parse(localStorage.getItem(LS+k))}catch(e){return null}},set:(k,v)=>{try{localStorage.setItem(LS+k,JSON.stringify(v))}catch(e){}}};

/* ---------- theme ---------- */
if(store.get('theme')==='light')document.body.classList.add('light');
$('#theme').onclick=()=>{document.body.classList.toggle('light');store.set('theme',document.body.classList.contains('light')?'light':'dark')};

/* ---------- syntax highlight ---------- */
const esc=s=>s.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');
function hl(src,rules){
  // rules: [regex, cls]; combined sticky scan
  let out='',i=0;const re=new RegExp(rules.map(r=>'('+r[0].source+')').join('|'),'gm');let m;
  while((m=re.exec(src))){if(m[0]===''){re.lastIndex++;continue}
    out+=esc(src.slice(i,m.index));let g=1;for(;g<=rules.length;g++)if(m[g]!==undefined)break;
    const cls=rules[g-1][1];out+=cls?'<span class="tk-'+cls+'">'+esc(m[0])+'</span>':esc(m[0]);i=re.lastIndex}
  return out+esc(src.slice(i));
}
const LANGS={
  sa:[[/\/\/.*$/,'com'],[/\/\*[\s\S]*?\*\//,'com'],[/"(?:\\.|[^"\\])*"/,'str'],[/\b(?:fn|var|if|else|while|for|break|continue|return|print|write|eprint)\b/,'kw'],[/\b(?:int|double|string|void)\b/,'ty'],[/\b\d+(?:\.\d+)?\b/,'num'],[/\b[A-Za-z_]\w*(?=\s*\()/,'fn']],
  c:[[/\/\/.*$/,'com'],[/\/\*[\s\S]*?\*\//,'com'],[/"(?:\\.|[^"\\])*"/,'str'],[/'(?:\\.|[^'\\])'/,'str'],[/^\s*#\s*\w+/,'kw'],[/\b(?:if|else|while|for|do|return|break|continue|switch|case|default|struct|typedef|enum|union|static|const|extern|sizeof|goto|unsigned|signed|volatile|inline)\b/,'kw'],[/\b(?:void|int|char|double|float|long|short|bool|size_t|int64_t|int32_t|uint64_t|uint8_t|FILE|LLVM\w+Ref|LLVM\w+)\b/,'ty'],[/\b(?:0x[0-9a-fA-F]+|\d+(?:\.\d+)?)\b/,'num'],[/\b[A-Za-z_]\w*(?=\s*\()/,'fn']],
  ir:[[/;.*$/,'com'],[/c?"(?:\\.|[^"\\])*"/,'str'],[/^[\w.]+:/,'lbl'],[/\blabel\s+%[\w.]+/,'lbl'],[/[%@][\w.\-]+/,'reg'],[/\b(?:define|declare|internal|private|global|constant|unnamed_addr|local_unnamed_addr|target|datalayout|triple|source_filename|attributes|align|nounwind|noreturn|cold|noundef|tail|zeroinitializer|to|nsw|nuw|true|false)\b/,'kw'],[/\b(?:i1|i8|i16|i32|i64|i128|double|float|ptr|void|label)\b/,'ty'],[/\b(?:alloca|load|store|br|ret|call|icmp|fcmp|add|sub|mul|sdiv|srem|udiv|fadd|fsub|fmul|fdiv|frem|phi|select|zext|sext|trunc|sitofp|fptosi|fpext|fptrunc|getelementptr|unreachable|xor|and|or|switch|eq|ne|slt|sle|sgt|sge|oeq|one|olt|ole|ogt|oge|uno)\b/,'fn'],[/-?\b\d+(?:\.\d+(?:e[+-]?\d+)?)?\b/,'num']],
  sh:[[/#.*$/,'com'],[/"(?:\\.|[^"\\])*"|'[^']*'/,'str'],[/^\s*\$/,'kw'],[/\s--?[\w-]+(=\S*)?/,'ty'],[/\b(?:make|clang|clang-19|llc-19|opt-19|lli-19|llvm-config-19|llvm-dis-19|llvm-as-19|llvm-dwarfdump-19|gdb|lldb|valgrind|git|apt|sudo|diff|cat|echo|cd)\b/,'fn']],
  asm:[[/[#;].*$/,'com'],[/^\s*[\w.]+:/,'lbl'],[/^\s*\.\w+/,'kw'],[/%\w+/,'reg'],[/\$-?\d+/,'num'],[/\b(?:mov\w*|push\w*|pop\w*|call\w*|ret\w*|jmp|j\w+|cmp\w*|test\w*|add\w*|sub\w*|imul\w*|idiv\w*|lea\w*|xor\w*|cltq|cqto|cltd|movs\w*|cvt\w*)\b/,'fn']],
  json:[[/"(?:\\.|[^"\\])*"(?=\s*:)/,'ty'],[/"(?:\\.|[^"\\])*"/,'str'],[/-?\b\d+(?:\.\d+)?\b/,'num'],[/\b(?:true|false|null)\b/,'kw']],
  ebnf:[[/\(\*[\s\S]*?\*\)/,'com'],[/^#.*$/,'com'],[/"[^"]*"/,'str'],[/\b[A-Z_]{2,}\b/,'ty'],[/^[a-z_]+(?=\s*=)/,'fn']],
};
function highlightAll(root=document){
  $$('pre>code[class*="lang-"]',root).forEach(c=>{if(c.dataset.hl)return;const lang=(c.className.match(/lang-(\w+)/)||[])[1];
    if(LANGS[lang])c.innerHTML=hl(c.textContent,LANGS[lang]);c.dataset.hl=1});
  $$('pre',root).forEach(p=>{if(p.querySelector('.copy'))return;const b=document.createElement('button');b.className='btn copy';b.textContent='copiar';
    b.onclick=()=>{const t=p.querySelector('code')?p.querySelector('code').innerText:p.innerText;navigator.clipboard&&navigator.clipboard.writeText(t).then(()=>{b.textContent='copiado ✓';setTimeout(()=>b.textContent='copiar',1200)})};p.appendChild(b)});
}
window.__hl=highlightAll;

/* ---------- tabs ---------- */
function initTabs(root=document){
  $$('.tabs',root).forEach(t=>{if(t.dataset.init)return;t.dataset.init=1;const panes=$$(':scope>.pane',t);const bar=document.createElement('div');bar.className='tabbar';
    panes.forEach((p,i)=>{const b=document.createElement('button');b.textContent=p.dataset.tab;b.onclick=()=>{panes.forEach(x=>x.classList.remove('on'));$$('button',bar).forEach(x=>x.classList.remove('on'));p.classList.add('on');b.classList.add('on')};bar.appendChild(b);if(i===0){p.classList.add('on');b.classList.add('on')}});
    t.prepend(bar)});
}
window.__tabs=initTabs;

/* ---------- TOC + scrollspy ---------- */
const side=$('#side');const heads=$$('main h1[id], main h2[id]');
heads.forEach(h=>{const a=document.createElement('a');a.href='#'+h.id;a.className=h.tagName.toLowerCase();a.textContent=h.dataset.short||(h.querySelector('.num')?h.querySelector('.num').textContent+' · '+h.textContent.slice(h.querySelector('.num').textContent.length):h.textContent);a.dataset.for=h.id;side.appendChild(a)});
const links=Object.fromEntries($$('a',side).map(a=>[a.dataset.for,a]));
const obs=new IntersectionObserver(es=>{es.forEach(e=>{if(e.isIntersecting){$$('a.active',side).forEach(x=>x.classList.remove('active'));const a=links[e.target.id];if(a){a.classList.add('active');a.scrollIntoView({block:'nearest'})}}})},{rootMargin:'-60px 0px -75% 0px'});
heads.forEach(h=>obs.observe(h));

/* ---------- checklists + progress ---------- */
const checks=$$('.check input[data-id]');
function updateProgress(){const done=checks.filter(c=>c.checked).length;const pct=checks.length?Math.round(100*done/checks.length):0;
  $('#progress>div').style.width=pct+'%';$('#progtxt').textContent=done+'/'+checks.length+' passos ('+pct+'%)';
  $$('section.ch').forEach(s=>{const cs=$$('.check input[data-id]',s);const h=s.querySelector('h1[id]');if(h&&links[h.id])links[h.id].classList.toggle('done',cs.length>0&&cs.every(c=>c.checked))})}
checks.forEach(c=>{c.checked=!!store.get('chk:'+c.dataset.id);c.closest('.check').classList.toggle('done',c.checked);
  c.onchange=()=>{store.set('chk:'+c.dataset.id,c.checked);c.closest('.check').classList.toggle('done',c.checked);updateProgress()}});
updateProgress();
$('#reset').onclick=()=>{if(confirm('Zerar todo o progresso salvo neste navegador?')){checks.forEach(c=>{c.checked=false;store.set('chk:'+c.dataset.id,false);c.closest('.check').classList.remove('done')});updateProgress()}};

/* ---------- quizzes ---------- */
$$('.quiz').forEach((q,qi)=>{const ans=q.dataset.answer;$$('label',q).forEach(l=>{const inp=l.querySelector('input');inp.name='quiz'+qi;
  inp.onchange=()=>{$$('label',q).forEach(x=>x.classList.remove('right','wrong'));l.classList.add(inp.value===ans?'right':'wrong');if(inp.value!==ans){const r=$$('label',q).find(x=>x.querySelector('input').value===ans);r&&r.classList.add('right')}q.classList.add('answered')}})});

/* ---------- search ---------- */
const blocks=$$('main section.ch > *');
let st;$('#search').addEventListener('input',e=>{clearTimeout(st);st=setTimeout(()=>doSearch(e.target.value.trim().toLowerCase()),150)});
function doSearch(q){
  $$('mark.hl-hit').forEach(m=>{m.replaceWith(document.createTextNode(m.textContent))});
  blocks.forEach(b=>b.classList.remove('hidden-by-search'));
  if(q.length<2)return;
  blocks.forEach(b=>{if(/^H[12]$/.test(b.tagName))return;if(!b.textContent.toLowerCase().includes(q))b.classList.add('hidden-by-search');else markText(b,q)});
}
function markText(el,q){const w=document.createTreeWalker(el,NodeFilter.SHOW_TEXT);const hits=[];let n;while((n=w.nextNode()))if(n.nodeValue.toLowerCase().includes(q)&&!n.parentElement.closest('script,style'))hits.push(n);
  hits.slice(0,200).forEach(n=>{const i=n.nodeValue.toLowerCase().indexOf(q);const r=document.createRange();r.setStart(n,i);r.setEnd(n,i+q.length);const m=document.createElement('mark');m.className='hl-hit';try{r.surroundContents(m)}catch(e){}})}
document.addEventListener('keydown',e=>{if(e.key==='/'&&document.activeElement.tagName!=='INPUT'){e.preventDefault();$('#search').focus()}if(e.key==='Escape'){$('#search').value='';doSearch('')}});

/* ---------- pipeline explorer ---------- */
const DATA=window.SAMPLES||{};
function tree(v,key){
  if(v===null||typeof v!=='object'){return '<li><span class="k" style="cursor:default">'+esc(key)+'</span>: <span class="v">'+esc(JSON.stringify(v))+'</span></li>'}
  const entries=Array.isArray(v)?v.map((x,i)=>[i,x]):Object.entries(v).filter(([k])=>k!=='Location'&&k!=='FileName');
  const t=v.InferredType||v.TargetType||v.ReturnType;
  return '<li><span class="k">'+esc(String(key))+'</span>'+(t?' <span class="t">: '+esc(t)+'</span>':'')+'<ul>'+entries.filter(([k])=>!['InferredType','TargetType'].includes(k)||typeof v[k]==='object').map(([k,x])=>tree(x,k)).join('')+'</ul></li>';
}
function flattenTails(o){ // turn StatementTail/ArithmeticExpressionTail chains into arrays for readability
  if(Array.isArray(o))return o.map(flattenTails);
  if(o&&typeof o==='object'){const r={};for(const[k,v]of Object.entries(o)){r[k]=flattenTails(v)}return r}return o;
}
const ex=$('#explorer');
if(ex&&Object.keys(DATA).length){
  const sel=$('select',ex);Object.keys(DATA).forEach(k=>{const o=document.createElement('option');o.value=k;o.textContent=DATA[k].title;sel.appendChild(o)});
  const out=$('.ex-out',ex);
  function render(){const d=DATA[sel.value];
    const panes=[['Fonte','sa',d.src],['1 · Tokens','',d.tokens],['2 · AST (árvore)','TREE',d.ast],['3 · AST tipada','TREE',d.typed],['4 · LLVM IR -O0','ir',d.O0],['5 · LLVM IR -O2','ir',d.O2],['6 · Assembly x86-64 -O2','asm',d.asm],['7 · Execução','sh',d.out]];
    out.innerHTML='<div class="tabs">'+panes.map(([n,l,c])=>'<div class="pane" data-tab="'+n+'">'+(l==='TREE'?'<div class="tree"><ul>'+tree(flattenTails(JSON.parse(c)),'Program')+'</ul></div>':'<pre><code class="lang-'+l+'">'+esc(c)+'</code></pre>')+'</div>').join('')+'</div><p class="small">'+d.note+'</p>';
    initTabs(out);highlightAll(out);
    $$('.tree .k',out).forEach(k=>k.onclick=()=>k.parentElement.classList.toggle('closed'));
  }
  sel.onchange=render;render();
}

/* ---------- CFG tracer ---------- */
const tr=$('#tracer');
if(tr){
  // program: sum=0; for(i=0;i<6;i=i+1){ if(i%2==0) continue; sum=sum+i; } print(sum);
  const steps=[];let i=0,sum=0;const push=(b,msg)=>steps.push({b,i,sum,msg});
  push('entry','sum = 0; i = 0  →  br for.cond');
  while(true){push('for.cond','i < 6 ? ('+i+' < 6 = '+(i<6)+')');if(!(i<6))break;
    push('for.body','i % 2 == 0 ? ('+i%2+' == 0 = '+(i%2==0)+')');
    if(i%2==0){push('if.then','continue  →  br for.step');}
    else{push('if.end','sum = sum + i  →  '+sum+' + '+i+' = '+(sum+i));sum+=i;}
    push('for.step','i = i + 1  →  '+(i+1));i++;}
  push('for.end','print(sum)  →  '+sum);
  let k=0;const show=()=>{const s=steps[k];$$('.blk',tr).forEach(b=>b.classList.toggle('on',b.dataset.b===s.b));
    $('.v-i',tr).textContent=s.i;$('.v-sum',tr).textContent=s.sum;$('.v-step',tr).textContent=(k+1)+' / '+steps.length;$('.v-msg',tr).textContent=s.msg;};
  $('.t-next',tr).onclick=()=>{if(k<steps.length-1)k++;show()};$('.t-prev',tr).onclick=()=>{if(k>0)k--;show()};$('.t-reset',tr).onclick=()=>{k=0;show()};
  let timer=null;$('.t-play',tr).onclick=e=>{if(timer){clearInterval(timer);timer=null;e.target.textContent='▶ play';return}e.target.textContent='❚❚ pausa';timer=setInterval(()=>{if(k>=steps.length-1){clearInterval(timer);timer=null;e.target.textContent='▶ play';return}k++;show()},700)};
  show();
}

highlightAll();initTabs();
})();
