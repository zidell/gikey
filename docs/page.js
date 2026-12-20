// Korean is the static page fallback. Other languages are ordered en, zh, ja, es.
const translations = {
  tag: ['Click and scroll with your keyboard.', '用键盘点击和滚动。', 'キーボードでクリックとスクロール。', 'Haz clic y desplázate con el teclado.'],
  intro: ['Tap the same Ctrl key twice to label buttons and scrollable areas in the active window. Type the label you want. On macOS, double-tap Cmd.', '连按两次同一个 Ctrl 键，当前窗口的按钮和滚动区域就会显示字母。输入目标字母即可操作。macOS 请连按两次 Cmd。', '同じ Ctrl キーを2回押すと、今のウィンドウのボタンやスクロール領域に文字が表示されます。目的の文字を入力してください。macOS では Cmd を2回押します。', 'Pulsa dos veces la misma tecla Ctrl para ver las letras de los botones y las zonas de desplazamiento de la ventana activa. Escribe las letras que quieras. En macOS, pulsa Cmd dos veces.'],
  contents: ['Contents','目录','目次','Índice'],
  why: ['Motivation','开发初衷','開発のきっかけ','Motivación'],
  download: ['Download and installation','下载与安装','ダウンロードとインストール','Descarga e instalación'],
  how: ['How it works','使用方法','使い方','Cómo se usa'],
  preview: ['Preview','界面预览','プレビュー','Vista previa'],
  privacy: ['Privacy','隐私','プライバシー','Privacidad'],
  info: ['Distribution','发布信息','配布情報','Distribución'],
  reason: ['Reaching for the mouse to click a single button interrupts typing. Gikey lets you keep your hands on the keyboard without memorizing shortcuts for every app.', '打字时，为点一下按钮就要伸手去拿鼠标。用 Gikey，双手可以留在键盘上，也不用记住每个应用的快捷键。', '文章を書いている途中で、ボタンを一つ押すためにマウスに手を伸ばす。そんなとき、アプリごとのショートカットを覚えずにキーボードだけで作業を続けたくて Gikey を作りました。', 'Al escribir, tener que buscar el ratón para pulsar un botón rompe el ritmo. Gikey permite seguir con las manos en el teclado sin memorizar los atajos de cada aplicación.'],
  zip: ['Download source code (ZIP)','下载源代码 (ZIP)','ソースコードをダウンロード (ZIP)','Descargar código fuente (ZIP)'],
  build: ['Build from source with CMake and Qt 6. Check the requirements for your platform below.','目前需要使用 CMake 和 Qt 6 从源码构建。请查看下方对应系统的要求。','現在は CMake と Qt 6 でソースからビルドします。各 OS の要件は以下をご覧ください。','Compila el código fuente con CMake y Qt 6. Consulta los requisitos de tu sistema.'],
  click: ['Type a yellow hint to click once.','输入黄色提示字母即可单击。','黄色の文字を入力するとクリックできます。','Escribe la etiqueta amarilla para hacer clic.'],
  scroll: ['Type a blue hint, then press D to scroll up or F to scroll down.','输入蓝色提示字母，然后按 D 向上滚动，按 F 向下滚动。','青い文字を入力し、D で上、F で下にスクロールします。','Escribe la etiqueta azul y pulsa D para subir o F para bajar.'],
  grid: ['For unlabeled targets, press Backspace to narrow down a point on a 3×3 grid. Esc cancels.','没有提示时，按退格键用九宫格逐步定位。按 Esc 取消。','文字がない場所は Backspace で 3×3 のマスを使って絞り込みます。Esc でキャンセルします。','Si no hay etiqueta, pulsa Retroceso para precisar la posición en una cuadrícula de 3×3. Esc cancela.'],
  try: ['Try this mock file list. Press A to mark it as a favorite, or S then F to scroll down. You can also tap the keys on screen.','这是模拟文件列表。按 A 收藏，或先按 S 再按 F 向下滚动。也可以点击屏幕上的按键。','ファイル一覧のモックです。A でお気に入りに追加、S の後に F で下にスクロールします。画面のキーも押せます。','Prueba esta lista simulada. Pulsa A para añadirla a favoritos o S y luego F para bajar. También puedes tocar las teclas en pantalla.'],
  files: ['My files','我的文件','マイファイル','Mis archivos'],
  favorite: ['Favorite','收藏','お気に入り','Favorito'],
  ready: ['Choose a hint','选择提示','文字を選択','Elige una etiqueta'],
  reset: ['Restart','重新开始','やり直す','Reiniciar'],
  local: ['Gikey uses OS accessibility features to find elements in the active window. Hints are generated locally without an external AI service or API key.','Gikey 通过系统辅助功能查找当前窗口的元素。提示在本机生成，无需外部 AI 服务或 API 密钥。','Gikey は OS のアクセシビリティ機能で現在のウィンドウの要素を探します。文字の生成は端末内で行い、外部 AI サービスや API キーは不要です。','Gikey usa las funciones de accesibilidad del sistema para localizar elementos en la ventana activa. Genera las etiquetas en el dispositivo sin servicios externos de IA ni claves de API.']
};
const requested = new URLSearchParams(location.search).get('lang') || navigator.language;
const code = requested.toLowerCase().split('-')[0];
const index = ['en','zh','ja','es'].indexOf(code);
const lang = code === 'ko' ? 'ko' : ['en','zh-CN','ja','es'][Math.max(0,index)];
document.documentElement.lang = lang;
document.querySelector('nav a[lang="' + lang + '"]').setAttribute('aria-current','page');
if (lang !== 'ko') {
  for (const node of document.querySelectorAll('[data-t]')) {
    node.textContent = translations[node.dataset.t][Math.max(0,index)];
  }
  document.title = 'Gikey — ' + document.querySelector('i').textContent;
}

const demo = document.querySelector('.demo');
const list = demo.querySelector('.list');
const star = demo.querySelector('#star');
const statusLine = demo.querySelector('output');
const ready = statusLine.textContent;
const hints = demo.querySelectorAll('.hint');
const [up, down, reset] = demo.querySelectorAll('.controls button');
for (const name of ['Alpine','Brook','Canyon','Dune','Estuary','Forest','Glacier','Harbor','Island','Lake','Meadow','Ocean']) {
  const row = document.createElement('p');
  row.textContent = '📁  ' + name;
  list.append(row);
}
function showMode(mode) {
  for (const hint of hints) hint.hidden = mode !== 'hints';
  up.hidden = down.hidden = mode !== 'scroll';
  list.parentElement.classList.toggle('scrolling', mode === 'scroll');
  statusLine.textContent = mode === 'scroll' ? 'D ↑  /  F ↓  ·  Esc' :
    mode === 'done' ? 'A → ★' : ready;
  demo.focus({preventScroll:true});
}
function act(key) {
  if (key === 'escape') {
    showMode('hints');
  } else if (key === 'a' && !hints[0].hidden) {
    star.setAttribute('aria-pressed','true');
    star.querySelector('#icon').textContent = '★';
    showMode('done');
  } else if (key === 's' && !hints[1].hidden) {
    showMode('scroll');
  } else if (!up.hidden && (key === 'd' || key === 'f')) {
    list.scrollBy(0, key === 'd' ? -150 : 150);
  } else return false;
  return true;
}
hints[0].onclick = () => act('a');
hints[1].onclick = () => act('s');
star.onclick = () => {
  if (star.getAttribute('aria-pressed') === 'true') reset.click();
  else {
    showMode('hints');
    act('a');
  }
};
up.onclick = () => act('d');
down.onclick = () => act('f');
reset.onclick = () => {
  list.scrollTop = 0;
  star.setAttribute('aria-pressed','false');
  star.querySelector('#icon').textContent = '☆';
  showMode('hints');
};
document.addEventListener('keydown', event => {
  if (event.ctrlKey || event.altKey || event.metaKey || event.shiftKey || event.defaultPrevented) return;
  const rect = demo.getBoundingClientRect();
  if (rect.bottom <= 0 || rect.top >= innerHeight) return;
  if (!demo.contains(event.target) && (rect.top < 0 || rect.bottom > innerHeight)) return;
  if (event.target !== document.body && !demo.contains(event.target) && event.target.hash !== '#preview') return;
  if (act(event.key.toLowerCase())) event.preventDefault();
});
