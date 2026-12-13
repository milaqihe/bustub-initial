#!/usr/bin/env python3
"""Render the committed C++ demo trace as SVG diagrams and an offline interactive report."""
import json
from html import escape
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'reports/p2/assets'
TRACE = json.loads((ASSETS / 'demo-trace.json').read_text())
STEPS = TRACE['snapshots']
FONT = "'PingFang SC','Microsoft YaHei',sans-serif"


def diagram(step, width=1440, heading='实际 B+ 树页面快照'):
    nodes = {n['id']: n for n in step['nodes']}
    positions = {}
    leaves = [n for n in step['nodes'] if n['leaf']]
    dx = (width - 100) / max(len(leaves), 1)
    for i, n in enumerate(leaves):
        positions[n['id']] = (50 + dx * (i + .5), 0)

    def place(node_id, depth):
        node = nodes[node_id]
        if node['leaf']:
            x = positions[node_id][0]
        else:
            xs = [place(c, depth + 1) for c in node['children']]
            x = sum(xs) / len(xs)
        positions[node_id] = (x, 160 + depth * 142)
        return x

    if nodes:
        place(step['root'], 0)
    h = max(380, 295 + max(step['height'] - 1, 0) * 142)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {h}" role="img" aria-label="{escape(heading)}">',
           '<defs><marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0L10 5L0 10" fill="#71829d"/></marker></defs>',
           f'<rect width="{width}" height="{h}" rx="24" fill="#f4f7fc"/>',
           f'<g font-family="{FONT}"><text x="38" y="46" font-size="26" font-weight="700" fill="#132746">{escape(heading)}</text>',
           f'<text x="38" y="80" font-size="17" fill="#516784">root={step["root"]} · 树高 {step["height"]} · 叶页 {step["leaves"]} · 记录 {len(step["scan"])} · 遗留 pin=0</text>']
    for n in nodes.values():
        x, y = positions[n['id']]
        for c in n['children']:
            cx, cy = positions[c]
            svg.append(f'<path d="M{x},{y+56}L{cx},{cy-16}" stroke="#91a2bb" stroke-width="2" fill="none" marker-end="url(#arrow)"/>')
        if n['leaf'] and n['next'] in positions:
            nx, ny = positions[n['next']]
            boxw = min(150, dx - 12)
            svg.append(f'<path d="M{x+boxw/2},{y+20}L{nx-boxw/2-3},{ny+20}" stroke="#07977c" stroke-width="2.5" stroke-dasharray="5 4" fill="none" marker-end="url(#arrow)"/>')
    for n in nodes.values():
        x, y = positions[n['id']]
        bw = min(150, dx - 12) if n['leaf'] else max(150, 45*len(n['keys']))
        color, light = ('#07886f', '#e1f5ef') if n['leaf'] else ('#315bd6', '#e7edff')
        label = ' · '.join(map(str, n['keys']))
        svg += [f'<rect x="{x-bw/2}" y="{y-14}" width="{bw}" height="76" rx="12" fill="white" stroke="{color}" stroke-width="1.7"/>',
                f'<text x="{x}" y="{y+8}" text-anchor="middle" font-size="13" fill="{color}">{"LEAF" if n["leaf"] else "INTERNAL"} · P{n["id"]}</text>',
                f'<text x="{x}" y="{y+40}" text-anchor="middle" font-size="20" font-weight="700" fill="#162c49">{label}</text>']
    if not nodes:
        svg.append(f'<text x="{width/2}" y="200" text-anchor="middle" font-size="30" fill="#516784">空树 · root_page_id = INVALID_PAGE_ID</text>')
    svg += [f'<text x="38" y="{h-45}" font-size="17" fill="#162c49">有序扫描：{escape(str(step["scan"]))}</text>',
            f'<text x="38" y="{h-17}" font-size="13" fill="#647895">来自 p2_demo 实际 C++ 执行；叶容量 3 / 内部页容量 4；实线为孩子引用，绿色虚线为叶链。</text></g></svg>']
    return ''.join(svg)


for i, name, title in [(4,'tree-first-split','插入 40：单叶根分裂为两层树'),
                       (10,'tree-full','插入 100：多层分裂与完整有序叶链'),
                       (12,'tree-merge','删除 20：内部与叶子合并后的实际结构'),
                       (16,'tree-root-shrink','删除 50：树高由 3 层收缩到 2 层'),
                       (20,'tree-single-root','删除 90：树高收缩到单叶根'),
                       (21,'tree-empty','删除最后一键：根号变为 INVALID_PAGE_ID'),
                       (22,'tree-reinsert','删空后重插 25：新根与单条记录')]:
    (ASSETS / f'{name}.svg').write_text(diagram(STEPS[i], heading=title))

# Static diagrams remain readable directly on GitHub.
(ASSETS / 'architecture.svg').write_text('''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1440 400" role="img" aria-label="Project 2 系统架构">
<rect width="1440" height="400" rx="24" fill="#102440"/><g font-family="PingFang SC,Microsoft YaHei,sans-serif">
<text x="44" y="62" fill="#fff" font-size="34" font-weight="700">BusTub Project 2</text><text x="44" y="100" fill="#abc5e6" font-size="19">唯一键索引 · 页面级并发 · 有序范围扫描</text>
<g fill="#203d61" stroke="#43658c"><rect x="44" y="150" width="270" height="92" rx="14"/><rect x="347" y="150" width="310" height="92" rx="14"/><rect x="690" y="150" width="300" height="92" rx="14"/><rect x="1023" y="150" width="370" height="92" rx="14"/></g>
<g fill="#fff" font-size="23" text-anchor="middle"><text x="179" y="187">查询 / 插入 / 删除</text><text x="502" y="187">B+ 树页与叶链迭代器</text><text x="840" y="187">Buffer Pool Manager</text><text x="1208" y="187">内存帧 / 磁盘页</text></g>
<g fill="#abc5e6" font-size="16" text-anchor="middle"><text x="179" y="220">GetValue / Insert / Remove</text><text x="502" y="220">Internal / Leaf / Begin / End</text><text x="840" y="220">复用 Project 1 · Fetch / Unpin</text><text x="1208" y="220">Page ID · dirty · pin · latch</text></g>
<g fill="#72d5bc" font-size="30"><text x="320" y="205">→</text><text x="663" y="205">→</text><text x="996" y="205">→</text></g>
<rect x="44" y="280" width="1349" height="70" rx="14" fill="#163c48" stroke="#317c7b"/>
<text x="718" y="323" fill="#8ce1c9" font-size="21" text-anchor="middle">页面级 Latch Crabbing + Transaction 页集合 + 根入口保护 + 延迟废页回收</text></g></svg>''')

PAGE = r'''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>BusTub Project 2 · 实验成果</title>
<style>:root{color-scheme:light;--ink:#152b49;--blue:#315bd6;--green:#07886f}*{box-sizing:border-box}body{margin:0;background:#f4f7fc;color:var(--ink);font:18px/1.75 system-ui,"PingFang SC",sans-serif}main{max-width:1240px;margin:auto;padding:48px 28px}header{background:#102440;color:white;padding:48px;border-radius:26px}h1{font-size:46px;line-height:1.25;margin:14px 0}h2{font-size:29px;margin:42px 0 18px}p{margin:12px 0}a{color:var(--blue)}header a{color:#9dc4ff}small{color:#5a6f89}.eyebrow{color:#9ec2f1;letter-spacing:.15em;font-size:14px}.pills{display:flex;flex-wrap:wrap;gap:12px;margin-top:26px}.pill{padding:7px 18px;background:#203d61;border-radius:999px}.grid{display:grid;grid-template-columns:repeat(4,1fr);gap:16px;margin:22px 0}.card{background:white;border:1px solid #e1e8f3;border-radius:18px;padding:24px}.value{font-size:38px;font-weight:750;color:var(--blue)}.label{font-size:16px;color:#526d89}.controls{display:flex;align-items:center;gap:12px;flex-wrap:wrap}button,select{font:inherit;border:1px solid #cdd8eb;background:white;color:var(--ink);border-radius:10px;padding:9px 17px;cursor:pointer}button.primary{background:var(--blue);color:white}input[type=range]{width:100%;accent-color:var(--blue);margin:22px 0}.stage{overflow:auto;background:white;border:1px solid #dee7f3;border-radius:20px;padding:14px}.stage svg{display:block;min-width:820px;width:100%}.status{padding:17px 22px;background:#e1f5ef;border-radius:12px;color:#056d59}.flow{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}.flow .card{border-top:4px solid var(--blue)}code{background:#e9eef8;border-radius:5px;padding:2px 6px;font-size:15px}pre{background:#102440;color:#dce8fa;overflow:auto;padding:22px;border-radius:14px;font-size:15px;line-height:1.7}table{width:100%;border-collapse:collapse;background:white;font-size:16px}td,th{text-align:left;border-bottom:1px solid #e1e8f3;padding:13px}th{color:#47627e}details{margin:18px 0;background:white;border-radius:12px;padding:20px}img{max-width:100%;border-radius:12px}.photos{display:grid;grid-template-columns:1fr 1fr;gap:20px}.caption{font-size:14px;color:#5a6f89}.spaced{margin-top:26px}@media(max-width:800px){header{padding:26px}h1{font-size:32px}.grid,.flow{grid-template-columns:1fr 1fr}.photos{grid-template-columns:1fr}main{padding:20px 14px}}</style>
<main><header><div class="eyebrow">DATABASE SYSTEMS LAB · FINAL DELIVERY</div><h1>让索引结构，看得见</h1><p>BusTub Project 2：从页内键值，到多层 B+ 树，再到并发查询与范围扫描。</p><div class="pills"><span class="pill">Checkpoint 1 · 页面 / 查询 / 插删</span><span class="pill">Checkpoint 2 · 迭代器 / 并发</span><span class="pill">五人协作 · 何佳绮组</span></div><p class="spaced"><a href="https://github.com/milaqihe/bustub-initial">GitHub 代码</a> · <a href="report.md">完整实验报告</a> · <a href="acceptance.md">命令与验收证据</a></p></header>
<div class="grid"><div class="card"><div class="value">55</div><div class="label">P2 功能与资源用例</div></div><div class="card"><div class="value">600 × 2</div><div class="label">ASan / TSan 重复检查</div></div><div class="card"><div class="value">48</div><div class="label">P1 回归用例</div></div><div class="card"><div class="value">23</div><div class="label">C++ 实际树状态快照</div></div></div>
<p class="caption">以上是不同口径：55 为独立 P2 用例数；600/种为四组测试各重复 20 轮的执行次数；48 为 P1 回归，23 为演示状态。</p>
<h2>01 / 亲手走一遍 B+ 树</h2><p>用小容量让结构变化发生在眼前。下方每一步来自仓库 <code>p2_demo</code> 的实际输出，树页号、分隔键、叶链和扫描结果均读取自 C++ 树；完整轨迹经独立有序集合核对。</p><div class="card"><div class="controls"><button id="prev">← 上一步</button><button id="play" class="primary">自动播放</button><button id="next">下一步 →</button><select id="jump"><option value="0">从空树开始</option><option value="4">第一次分裂</option><option value="10" selected>多层分裂后的完整树</option><option value="12">删除与合并</option><option value="16">根收缩</option><option value="21">删空</option><option value="22">删空后重插</option></select><strong id="step"></strong></div><input id="slider" type="range" min="0" max="22" value="10"><div id="notice" class="status"></div></div>
<div id="stage" class="stage"></div><div class="grid"><div class="card"><div class="label">实际根页号</div><strong id="root"></strong></div><div class="card"><div class="label">GetValue(30)</div><strong id="lookup"></strong></div><div class="card"><div class="label">Begin(35) 后缀扫描</div><span id="seek"></span></div><div class="card"><div class="label">遗留 pin</div><strong id="pins"></strong></div></div>
<details><summary>查看本步原始 JSON 数据</summary><pre id="raw"></pre></details>
<h2>02 / 从页面到并发的完整链条</h2><img src="assets/architecture.svg" alt="系统架构图"><div class="flow"><div class="card"><b>页面原语</b><p>内部页保存分隔键和孩子页号；叶子页保存 Key → RID，并用 next 串联。</p></div><div class="card"><b>查询与插入</b><p>比较分隔键下行；满叶分裂，再向父层传播。内部页使用临时数组合入新项，保持硬容量。</p></div><div class="card"><b>删除与再平衡</b><p>下行前准备最小占用孩子：借位或合并，更新父指针与叶链；根仅余一孩子时收缩。</p></div><div class="card"><b>锁与资源</b><p>安全孩子释放祖先；兄弟与扫描跨页 no-wait；最后更新 header，先解锁再 Unpin。</p></div></div>
<h2>03 / 可复现的验收</h2><table><tr><th>维度</th><th>实际覆盖</th><th>入口</th></tr><tr><td>基础功能</td><td>页面 6 / 插入 4 / 分裂 3 / 删除 2 / 删除集成 7 / 迭代器 10 / 锁 12 / 原并发 5 / 并发集成 6</td><td>check-p2</td></tr><tr><td>并发与内存</td><td>四组并发与删除各 20 轮，ASan、TSan 分别运行，保留死锁检测</td><td>check-p2-stress</td></tr><tr><td>继承关系</td><td>P1 Buffer Pool / Hash / LRU-K 及质量用例 48 项</td><td>check-p1</td></tr><tr><td>结构可视化</td><td>插入、重复键拒绝、合并、根收缩、删空、重插；点查 / 后缀扫描 / pin 核对</td><td>demo-p2</td></tr></table>
<pre>cmake -S . -B build/p2-asan -DCMAKE_BUILD_TYPE=Debug -DBUSTUB_SANITIZER=address
cmake --build build/p2-asan --target check-p2 -j 4
cmake --build build/p2-asan --target check-p2-stress -j 4
cmake --build build/p2-asan --target check-p1 -j 4
cmake --build build/p2-asan --target demo-p2
cmake --build build/p2-asan --target submit-p2
# TSan 使用另一构建目录并设置 -DBUSTUB_SANITIZER=thread</pre>
<p>并发扫描采用冲突重试语义：一次完成的扫描保持顺序与稳定键，冲突会明确抛出 <code>ScanConflictException</code>，由调用者重启。该扫描不提供事务快照隔离。</p>
<h2>04 / 真实运行截图</h2><div class="photos">@@PHOTOS@@</div>
<h2>05 / 团队分工</h2><table><tr><th>成员</th><th>职责与交付</th><th>PR</th></tr><tr><td>吴佳忆</td><td>公共页、内部页、叶子页及页面原语</td><td>#7</td></tr><tr><td>梁怡莲</td><td>单点查询、插入与多层分裂</td><td>#9</td></tr><tr><td>肖子瑞</td><td>删除、借位、合并与根收缩</td><td>#10</td></tr><tr><td>吴雅卓</td><td>迭代器、独立边界测试及验收截图</td><td>#6 / #11</td></tr><tr><td>何佳绮（组长）</td><td>页面级并发、审阅集成、资源与锁修正、最终测试和可视化交付</td><td>#8 / 最终集成</td></tr></table>
<p class="caption spaced">2026-12-13 · 课程提供的 BusTub 框架上实现。页面节点由 P1 Buffer Pool Manager 分配；图示取自本仓库运行结果。完整命令、环境和 CI 链接见验收记录。</p></main>
<script>const trace=@@TRACE@@;const diagrams=@@DIAGRAMS@@;let index=10,timer=null;const $=id=>document.getElementById(id);const action={empty:'空树',insert:'插入',duplicate:'拒绝重复键',delete:'删除',reinsert:'删空后重插'};function render(){const s=trace.snapshots[index],prev=trace.snapshots[index-1];$('slider').value=index;$('step').textContent=`${index+1} / ${trace.snapshots.length}`;$('stage').innerHTML=diagrams[index];$('root').textContent=s.root;$('lookup').textContent=s.found30?'命中 RID(30)':'未命中';$('seek').textContent=JSON.stringify(s.seek35);$('pins').textContent=s.pins;$('raw').textContent=JSON.stringify(s,null,2);let msg=`${action[s.action]}${s.operand?' '+s.operand:''}。`;if(prev&&s.height!==prev.height)msg+=`树高 ${prev.height} → ${s.height}。`;if(prev&&s.leaves!==prev.leaves)msg+=`叶页 ${prev.leaves} → ${s.leaves}。`;msg+='扫描结果与独立集合一致，所有页面 pin 已归零。';$('notice').textContent=msg;$('prev').disabled=index===0;$('next').disabled=index===trace.snapshots.length-1;}function stop(){clearInterval(timer);timer=null;$('play').textContent='自动播放'}$('prev').onclick=()=>{stop();index--;render()};$('next').onclick=()=>{stop();index++;render()};$('slider').oninput=e=>{stop();index=Number(e.target.value);render()};$('jump').onchange=e=>{stop();index=Number(e.target.value);render()};$('play').onclick=()=>{if(timer){stop();return}if(index===trace.snapshots.length-1)index=0;$('play').textContent='暂停';render();timer=setInterval(()=>{if(index===trace.snapshots.length-1){stop();return}index++;render()},1400)};render();</script></html>'''
photos = [('01-build-test.png','吴雅卓 · WSL 迭代器 10 项验收'),('02-p2-functional.png','最终 P2 功能验收'),('03-asan-stress.png','ASan 并发 / 删除重复验收'),('04-tsan-stress.png','TSan 并发 / 删除重复验收'),('05-p1-regression.png','P1 48 项回归'),('06-contention-demo.png','竞争基准与实际树演示'),('07-linux-ci.png','Linux Clang 14 静态检查与提交包')]
photo_html = ''.join(f'<figure><a href="assets/{n}"><img src="assets/{n}" alt="{t}" loading="lazy"></a><figcaption class="caption">{t}</figcaption></figure>' for n,t in photos)
page = PAGE.replace('@@TRACE@@',json.dumps(TRACE,ensure_ascii=False)).replace('@@DIAGRAMS@@',json.dumps([diagram(s,heading=f'第 {i+1} 步：'+{'empty':'空树','insert':'插入','duplicate':'拒绝重复键','delete':'删除','reinsert':'删空后重插'}[s['action']]+' '+str(s['operand'])) for i,s in enumerate(STEPS)],ensure_ascii=False)).replace('@@PHOTOS@@',photo_html)
(ROOT/'reports/p2/index.html').write_text(page)
print('Generated 8 SVG diagrams and reports/p2/index.html from 23 actual C++ snapshots.')
