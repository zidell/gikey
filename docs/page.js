// Korean is the static page fallback. Other languages are ordered en, zh, ja, es.
const translations = {
  story: [
    'Vimium lets me browse the web using just the keyboard. It inspired me to bring the same controls to the entire desktop.',
    'Vimium 让我只用键盘就能浏览网页。受它启发，我希望能用同样的方式操作整个桌面。',
    'マウスを使わずキーボードだけでウェブを操作できる Vimium にヒントを得ました。ブラウザの外でも、デスクトップ全体を同じように操作したいと思ったのです。',
    'Me inspiré en Vimium, que permite navegar por la web usando solo el teclado. Quería controlar todo el escritorio de la misma manera.'
  ],
  platforms: [
    'Many of the tools I tried felt slow or only worked on one operating system. So I built Gikey to work on Windows, macOS, and Linux.',
    '我试过的许多工具要么响应慢，要么只能在某个操作系统上运行。于是我开发了 Gikey，让它在 Windows、macOS 和 Linux 上都能使用。',
    '試したツールの多くは反応が遅かったり、特定の OS でしか使えなかったりしました。そこで、Windows、macOS、Linux のどれでも使える Gikey を作りました。',
    'Muchas de las herramientas que probé respondían con lentitud o solo funcionaban en un sistema operativo. Por eso creé Gikey para Windows, macOS y Linux.'
  ],
  browsers: [
    'Gikey officially supports only Chromium-based browsers, such as Chrome and Edge.',
    '浏览器方面，Gikey 仅正式支持 Chrome、Edge 等基于 Chromium 的浏览器。',
    'ブラウザは Chrome や Edge など、Chromium ベースのもののみを公式にサポートしています。',
    'Gikey solo ofrece soporte oficial para navegadores basados en Chromium, como Chrome y Edge.'
  ],
  intro: ["Double-tap the same Ctrl key on Windows or Linux, or Cmd on macOS. Hints appear on buttons and scrollable areas in the active window.", "在 Windows 和 Linux 上连按两次同一个 Ctrl 键，在 macOS 上连按两次 Cmd 键。当前窗口的按钮和滚动区域会显示提示字母。", "Windows と Linux では同じ Ctrl キーを、macOS では Cmd キーを2回押します。手前のウィンドウのボタンやスクロール領域にヒントが表示されます。", "Pulsa dos veces la misma tecla Ctrl en Windows o Linux, o Cmd en macOS. Aparecerán etiquetas en los botones y las zonas de desplazamiento de la ventana activa."],
  click: ["Type a yellow hint to click a button. In the video, A saves the trail.", "输入黄色提示字母即可单击按钮。视频中按 A 保存路线。", "黄色の文字を入力するとボタンをクリックできます。動画では A でルートを保存します。", "Escribe la etiqueta amarilla para pulsar el botón. En el vídeo, A guarda la ruta."],
  scroll: ["Type a blue hint to select an area, then press F to scroll down or D to scroll up. In the video, a second double-tap of Ctrl followed by S selects the article.", "输入蓝色提示字母选择区域，按 F 向下滚动，按 D 向上滚动。视频中再次连按两次 Ctrl 后按 S 选择正文。", "青い文字で領域を選び、F で下へ、D で上へスクロールします。動画ではもう一度 Ctrl を2回押し、S で本文を選びます。", "Elige una zona con la etiqueta azul. F baja y D sube. En el vídeo se pulsa Ctrl dos veces más y luego S para seleccionar el artículo."],
  web: ["With automatic web navigation enabled, F and D scroll the page directly in supported browsers without showing hints.", "启用网页自动导航后，在支持的浏览器正文中可以直接按 F 和 D 滚动，无需显示提示。", "ウェブ自動ナビゲーションが有効な場合、対応ブラウザの本文ではヒントを表示せずに F と D でスクロールできます。", "Con la navegación web automática activada, puedes desplazarte por la página con F y D sin mostrar las etiquetas en los navegadores compatibles."],
  grid: ["If a target has no hint, press Backspace and narrow it down on a 3×3 grid. Gikey clicks the center when the cell is at most 16×16 logical pixels. Esc cancels.", "目标没有提示时，按退格键在九宫格中逐步定位。选区宽高均不超过 16 个逻辑像素时，Gikey 会点击中心。按 Esc 取消。", "ヒントがない場所は Backspace で 3×3 のマスから絞り込みます。縦横ともに 16 論理ピクセル以下になると中央をクリックします。Esc でキャンセルします。", "Si no hay etiqueta, pulsa Retroceso y precisa la posición en una cuadrícula de 3×3. Gikey hace clic en el centro cuando la celda mide como máximo 16×16 píxeles lógicos. Esc cancela."],
  download: ['Download and installation','下载与安装','ダウンロードとインストール','Descarga e instalación'],
  how: ['How it works','使用方法','使い方','Cómo se usa'],
  zip: ['Download source code (ZIP)','下载源代码 (ZIP)','ソースコードをダウンロード (ZIP)','Descargar código fuente (ZIP)'],
  installMac: [
    'On Mac, open the DMG and drag Gikey to Applications. Allow Accessibility and Input Monitoring on first launch.',
    '在 Mac 上打开 DMG，将 Gikey 拖到“应用程序”文件夹。首次启动时请允许辅助功能和输入监控权限。',
    'Mac では DMG を開き、Gikey をアプリケーションフォルダにドラッグします。初回起動時にアクセシビリティと入力監視を許可してください。',
    'En Mac, abre el DMG y arrastra Gikey a Aplicaciones. Al abrirlo por primera vez, permite el acceso a Accesibilidad y Monitorización de entrada.'
  ],
  sourceBuild: ['Build from source', '从源码构建', 'ソースからビルド', 'Compilar desde el código fuente'],
  packages: ['The Windows build is unsigned. See the release notes for macOS signing and notarization status. On Linux, build from source for your installed KWin version.', 'Windows 版未签名，macOS 版的签名和公证状态请查看发布说明。Linux 版需根据本机 KWin 版本从源码构建。', 'Windows 版は未署名です。macOS 版の署名と公証の状況はリリースノートをご覧ください。Linux ではインストール済みの KWin に合わせてビルドしてください。', 'La versión de Windows no está firmada. Consulta la firma y notarización de macOS en las notas de la versión. En Linux, compila el código para tu versión de KWin.'],
  build: ['Build from source with CMake and Qt 6. Check the requirements for your platform below.','从源码构建需要 CMake 和 Qt 6。请查看下方对应系统的要求。','ソースからビルドするには CMake と Qt 6 が必要です。各 OS の要件は以下をご覧ください。','Compila el código fuente con CMake y Qt 6. Consulta los requisitos de tu sistema.'],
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
  document.title = 'Gikey — ' + ['Click and scroll with your keyboard', '用键盘点击和滚动', 'キーボードでクリックとスクロール', 'Haz clic y desplázate con el teclado'][Math.max(0,index)];
}
