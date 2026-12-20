// Korean is the static page fallback. Other languages are ordered en, zh, ja, es.
const translations = {
  caption: [
    'Browser example. Double-tap Ctrl to show hints only in the active window. A saves the trail. Double-tap Ctrl again, then press S to select the article. F scrolls down, D scrolls up, and Esc exits.',
    '浏览器演示。连按两次 Ctrl，只有当前窗口显示提示。按 A 保存路线。再次连按两次 Ctrl，按 S 选择正文。F 向下滚动，D 向上滚动，Esc 退出。',
    'ブラウザでの使用例です。Ctrl を2回押すと、手前のウィンドウだけに文字が表示されます。A でルートを保存し、もう一度 Ctrl を2回押して S で本文を選択します。F で下へ、D で上へスクロールし、Esc で終了します。',
    'Ejemplo en el navegador. Pulsa Ctrl dos veces para ver las etiquetas solo en la ventana activa. A guarda la ruta. Pulsa Ctrl dos veces más y luego S para seleccionar el artículo. F baja, D sube y Esc termina el recorrido.'
  ],
  tag: ['Click and scroll with your keyboard.', '用键盘点击和滚动。', 'キーボードでクリックとスクロール。', 'Haz clic y desplázate con el teclado.'],
  intro: ['Tap the same Ctrl key twice to label buttons and scrollable areas in the active window. Type the label you want. On macOS, double-tap Cmd.', '连按两次同一个 Ctrl 键，当前窗口的按钮和滚动区域就会显示字母。输入目标字母即可操作。macOS 请连按两次 Cmd。', '同じ Ctrl キーを2回押すと、今のウィンドウのボタンやスクロール領域に文字が表示されます。目的の文字を入力してください。macOS では Cmd を2回押します。', 'Pulsa dos veces la misma tecla Ctrl para ver las letras de los botones y las zonas de desplazamiento de la ventana activa. Escribe las letras que quieras. En macOS, pulsa Cmd dos veces.'],
  download: ['Download and installation','下载与安装','ダウンロードとインストール','Descarga e instalación'],
  how: ['How it works','使用方法','使い方','Cómo se usa'],
  zip: ['Download source code (ZIP)','下载源代码 (ZIP)','ソースコードをダウンロード (ZIP)','Descargar código fuente (ZIP)'],
  build: ['Build from source with CMake and Qt 6. Check the requirements for your platform below.','目前需要使用 CMake 和 Qt 6 从源码构建。请查看下方对应系统的要求。','現在は CMake と Qt 6 でソースからビルドします。各 OS の要件は以下をご覧ください。','Compila el código fuente con CMake y Qt 6. Consulta los requisitos de tu sistema.'],
  click: ['Type a yellow hint to click once.','输入黄色提示字母即可单击。','黄色の文字を入力するとクリックできます。','Escribe la etiqueta amarilla para hacer clic.'],
  scroll: ['Type a blue hint, then press D to scroll up or F to scroll down.','输入蓝色提示字母，然后按 D 向上滚动，按 F 向下滚动。','青い文字を入力し、D で上、F で下にスクロールします。','Escribe la etiqueta azul y pulsa D para subir o F para bajar.'],
  grid: ['For unlabeled targets, press Backspace to narrow down a point on a 3×3 grid. Esc cancels.','没有提示时，按退格键用九宫格逐步定位。按 Esc 取消。','文字がない場所は Backspace で 3×3 のマスを使って絞り込みます。Esc でキャンセルします。','Si no hay etiqueta, pulsa Retroceso para precisar la posición en una cuadrícula de 3×3. Esc cancela.'],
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
