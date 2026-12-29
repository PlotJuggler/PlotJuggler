<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_TW" sourcelanguage="en_US">
<context>
    <name>AboutDialog</name>
    <message>
        <location filename="../src/ui/AboutDialog.ui" line="+68"/>
        <source>Licensed under the Mozilla Public License 2.0</source>
        <translation>依 Mozilla Public License 2.0 授權</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler&quot;&gt;github.com/PlotJuggler/PlotJuggler&lt;/a&gt;</source>
        <translation>&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler&quot;&gt;github.com/PlotJuggler/PlotJuggler&lt;/a&gt;</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>&lt;a href=&quot;THIRD_PARTY_NOTICES.txt&quot;&gt;Third-party licences&lt;/a&gt;</source>
        <translation>&lt;a href=&quot;THIRD_PARTY_NOTICES.txt&quot;&gt;第三方授權條款&lt;/a&gt;</translation>
    </message>
</context>
<context>
    <name>AppLanguage</name>
    <message>
        <location filename="../src/main.cpp" line="+465"/>
        <source>Populate the datastore with generated sin/cos samples and one image.</source>
        <translation>使用產生的 sin/cos 樣本與一張影像填充資料儲存區。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Override the directory where extensions are discovered and managed.</source>
        <translation>覆寫用於探索及管理擴充套件的目錄。</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Load and validate every whitelisted plugin in this directory, then exit.</source>
        <translation>載入並驗證此目錄中所有白名單內的外掛程式，然後結束。</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Expected plugin as id=version; repeat once per whitelisted plugin.</source>
        <translation>以 id=version 指定預期外掛程式；每個白名單外掛程式重複一次此參數。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Compile and run a Python Data Processor headlessly, then exit.</source>
        <translation>在無介面模式下編譯並執行 Python 資料處理器，然後結束。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Check that hidden dock tabs keep their parent (offscreen by default), then exit.</source>
        <translation>檢查隱藏的停靠分頁是否保留其父物件（預設使用 offscreen），然後結束。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Load a layout on startup. Explicit data files replace its saved sources.</source>
        <translation>啟動時載入版面配置。明確指定的資料檔案會取代其儲存的資料來源。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Load a data file before the layout; repeat for multiple files.</source>
        <translation>在載入版面配置之前載入資料檔案；可重複指定多個檔案。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Data files to load before the layout.</source>
        <translation>在載入版面配置之前要載入的資料檔案。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Start looping playback automatically once a data source provides a time range (useful with --layout / --test-data for demos and profiling).</source>
        <translation>一旦資料來源提供時間範圍即自動開始循環播放（搭配 --layout / --test-data 適用於展示與效能分析）。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Don&apos;t display the splashscreen on startup.</source>
        <translation>啟動時不顯示啟動畫面。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Reveal developer-only preferences and tooling that are hidden in normal runs.</source>
        <translation>顯示一般執行時隱藏的開發人員專用偏好設定與工具。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Force plots onto the software raster canvas for this session, overriding the saved GPU canvas preference (does not change it).</source>
        <translation>此工作階段強制所有圖表使用軟體點陣畫布，覆寫已儲存的 GPU 畫布偏好設定（不會變更儲存值）。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Grab the first 3D view to a PNG after --screenshot-delay, then exit (non-zero on a missing or blank capture).</source>
        <translation>在 --screenshot-delay 後將第一個三維檢視擷取為 PNG 並結束（截圖遺失或空白時傳回非零結束碼）。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>ms to wait before the screenshot grab (default 7000).</source>
        <translation>截圖前等待的毫秒數（預設 7000）。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Write every diagnostic reported during this run to a JSON file on exit (full run, never truncated).</source>
        <translation>結束時將本次執行期間回報的所有診斷資訊寫入 JSON 檔案（完整記錄，不截斷）。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>With --layout: quit when the layout restore settles. Exit codes: 0 = restore committed, 1 = layout load failed, 2 = timed out (see --exit-after-layout-timeout); usage errors exit 64.</source>
        <translation>搭配 --layout：版面配置還原完成後結束。結束碼：0 = 還原已提交，1 = 版面配置載入失敗，2 = 逾時（見 --exit-after-layout-timeout）；使用方式錯誤結束碼為 64。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Seconds --exit-after-layout waits for settlement before exiting with code 2 (default 300).</source>
        <translation>--exit-after-layout 等待還原完成並以結束碼 2 結束的逾時秒數（預設 300）。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Let AI agents control this window for this run (MCP server on a free 127.0.0.1 port; see --mcp-bridge), whatever the Preferences setting.</source>
        <translation>無論偏好設定為何，允許 AI 代理程式在本次執行期間控制此視窗（在可用的 127.0.0.1 連接埠啟動 MCP 伺服器；見 --mcp-bridge）。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>With the MCP server on (implies --mcp): also give agents tools that read the widget tree and click and type like the user, under the user&apos;s dialogs too. For automated QA runs, best in a virtual display.</source>
        <translation>啟用 MCP 伺服器時（隱含 --mcp）：同時提供代理程式讀取控制項樹，以及如使用者般按一下與輸入的工具（亦作用於使用者對話方塊）。適用於自動化 QA 執行，建議在虛擬顯示器中使用。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Link this window to an AI agent through the relay at &lt;url&gt;, its secret in the url&apos;s key (pj_mcp_relay.py, as the browser build&apos;s ?mcp=&lt;url&gt; does).</source>
        <translation>透過位於 &lt;url&gt; 的中繼將此視窗連結至 AI 代理程式，金鑰位於 URL 的 key 參數中（pj_mcp_relay.py，與瀏覽器版的 ?mcp=&lt;url&gt; 相同）。</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Speak MCP over stdio, forwarding to a running PlotJuggler with MCP on (for agents).</source>
        <translation>透過 stdio 使用 MCP 通訊協定，轉發至已啟用 MCP 的執行中 PlotJuggler 執行個體（供代理程式使用）。</translation>
    </message>
    <message>
        <location filename="../tests/wasm_acceptance_probes.inc" line="+106"/>
        <location filename="../src/main.cpp" line="-136"/>
        <source>Interface language for this session (en_US; zh_CN and zh_TW are experimental).</source>
        <translation>此工作階段的介面語言（en_US；zh_CN 與 zh_TW 為實驗性支援）。</translation>
    </message>
</context>
<context>
    <name>BatchLoadDialog</name>
    <message>
        <location filename="../src/ui/BatchLoadDialog.ui" line="+27"/>
        <source>Several plugins can open these files. Which one should load them?</source>
        <translation>有多個外掛程式可以開啟這些檔案。請選擇要使用的外掛程式。</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Don&apos;t ask again for these file types in this session</source>
        <translation>這次工作階段不再詢問這些檔案類型</translation>
    </message>
    <message>
        <location line="+28"/>
        <source>Configuration dialogs:</source>
        <translation>設定對話方塊：</translation>
    </message>
    <message>
        <location line="+36"/>
        <source>Each checked file gets its own copy of the layout&apos;s tabs.</source>
        <translation>每個勾選的檔案都會有自己的一組版面配置分頁。</translation>
    </message>
</context>
<context>
    <name>CurveEditor</name>
    <message>
        <location filename="../../pj_plotting/widget/src/CurveEditor.ui" line="+37"/>
        <source>Curves</source>
        <translation>曲線</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Filter...</source>
        <translation>篩選…</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Curves options</source>
        <translation>曲線選項</translation>
    </message>
</context>
<context>
    <name>CurveListPanel</name>
    <message>
        <location filename="../src/ui/CurveListPanel.ui" line="+24"/>
        <source>Datasets</source>
        <translation>資料集</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Datasets options</source>
        <translation>資料集選項</translation>
    </message>
    <message>
        <location line="+24"/>
        <location line="+92"/>
        <source>Filter...</source>
        <translation>篩選…</translation>
    </message>
    <message>
        <location line="-80"/>
        <source>Show/hide plot series</source>
        <translation>顯示或隱藏繪圖序列</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Show/hide 2D image topics</source>
        <translation>顯示或隱藏二維影像主題</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Show/hide 3D scene topics</source>
        <translation>顯示或隱藏三維場景主題</translation>
    </message>
    <message>
        <location line="+44"/>
        <source>Custom Topics</source>
        <translation>自訂主題</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Add custom topic</source>
        <translation>新增自訂主題</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Edit the selected custom topic</source>
        <translation>編輯選取的自訂主題</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Custom topics options</source>
        <translation>自訂主題選項</translation>
    </message>
</context>
<context>
    <name>CustomWidgetConfigPanel</name>
    <message>
        <location filename="../src/ui/CustomWidgetConfigPanel.ui" line="+24"/>
        <source>Custom Widget</source>
        <translation>自訂控制項</translation>
    </message>
    <message>
        <location line="+83"/>
        <source>Inputs</source>
        <translation>輸入</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Settings</source>
        <translation>設定</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>This widget has no settings.</source>
        <translation>此控制項沒有設定。</translation>
    </message>
    <message>
        <location line="+62"/>
        <source>Choose a series</source>
        <translation>選擇序列</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Filter...</source>
        <translation>篩選…</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Double-click a series to wire it.</source>
        <translation>按兩下序列以連接。</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
</context>
<context>
    <name>DatasetInfoDialog</name>
    <message>
        <location filename="../src/ui/DatasetInfoDialog.ui" line="+27"/>
        <source>Property</source>
        <translation>屬性</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Value</source>
        <translation>值</translation>
    </message>
</context>
<context>
    <name>DatasetMergeActions</name>
    <message>
        <location filename="../src/DatasetMergeActions.cpp" line="+122"/>
        <source>Merging datasets is a destructive operation. Do you wish to proceed?</source>
        <translation>合併資料集是一項破壞性操作。是否繼續？</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The following datasets overlap in time:</source>
        <translation>以下資料集的時間範圍重疊：</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The following datasets have colliding data:</source>
        <translation>以下資料集存在資料衝突：</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>The following datasets contain object topics that will be merged into the result:</source>
        <translation>以下資料集包含物件主題，這些主題將一並合併到結果中：</translation>
    </message>
    <message>
        <location line="-99"/>
        <location line="+123"/>
        <location line="+45"/>
        <source>Cannot merge datasets</source>
        <translation>無法合併資料集</translation>
    </message>
    <message>
        <location line="-167"/>
        <source>A selected dataset is loading or reloading. Merge it once it has finished.</source>
        <translation>選取的某個資料集正在載入或重新載入。請等到載入完成後再合併。</translation>
    </message>
    <message>
        <location line="+123"/>
        <source>Stop streaming the live source before merging it with other datasets.</source>
        <translation>請先停止此串流資料來源的接收，再將其與其他資料集合併。</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>&quot;%1&quot;: marker sets with a different scope, target or owner</source>
        <translation>「%1」：標記集的範圍、目標或擁有者不同</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>canonical %1</source>
        <translation>%1（規範格式）</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>&quot;%1&quot;: %2 vs %3</source>
        <translation>「%1」：%2 與 %3</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>...and %1 more</source>
        <translation>…以及另外 %1 項</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>These object topics share a name but have incompatible types, formats or marker descriptions, so the datasets cannot be merged:</source>
        <translation>這些物件主題名稱相同，但類型、格式或標記描述不相容，因此無法合併資料集：</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Remove or rename the conflicting topic and try again.</source>
        <translation>請移除衝突主題或重新命名後重試。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Merge datasets</source>
        <translation>合併資料集</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Merge</source>
        <translation>合併</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
</context>
<context>
    <name>DerivedObjects</name>
    <message>
        <location filename="../../pj_runtime/src/DerivedObjects.cpp" line="+200"/>
        <source>cyclic on-demand dependency (or depends on a cycle)</source>
        <translation>隨需相依關係存在循環（或相依於循環）</translation>
    </message>
    <message>
        <location line="+346"/>
        <location line="+295"/>
        <source>invalid input dataset id</source>
        <translation>輸入資料集 ID 無效</translation>
    </message>
    <message>
        <location line="-278"/>
        <source>ambiguous input dataset path</source>
        <translation>輸入資料集路徑不明確</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>input dataset path is not loaded</source>
        <translation>輸入資料集路徑尚未載入</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>invalid input column</source>
        <translation>輸入欄無效</translation>
    </message>
    <message>
        <location line="+20"/>
        <location line="+112"/>
        <source>Could not restore transform &apos;%1&apos;: %2</source>
        <translation>無法還原轉換「%1」：%2</translation>
    </message>
    <message>
        <location line="-39"/>
        <source>Layout filter on &apos;%1/%2&apos; has no matching data; skipping.</source>
        <translation>版面配置中「%1/%2」上的濾波器沒有相符的資料；已略過。</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Layout filter &apos;%1&apos; is unknown to this PlotJuggler; skipping.</source>
        <translation>此 PlotJuggler 無法識別版面配置中的濾波器「%1」；已略過。</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Could not restore filter &apos;%1&apos;: %2</source>
        <translation>無法還原濾波器「%1」：%2</translation>
    </message>
    <message>
        <location line="+66"/>
        <source>ambiguous dataset identity</source>
        <translation>資料集身分不明確</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>dataset is not loaded</source>
        <translation>資料集尚未載入</translation>
    </message>
    <message>
        <location line="+49"/>
        <source>invalid query_time &apos;%1&apos;</source>
        <translation>query_time「%1」無效</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>invalid pinned time &apos;%1&apos;</source>
        <translation>固定時間「%1」無效</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>invalid upstream of input &apos;%1&apos;</source>
        <translation>輸入「%1」的上游無效</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>ambiguous input dataset</source>
        <translation>輸入資料集不明確</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>input dataset is not loaded</source>
        <translation>輸入資料集尚未載入</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>inputs resolve to different datasets</source>
        <translation>輸入解析至不同的資料集</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>invalid output &apos;%1&apos;: %2</source>
        <translation>輸出「%1」無效：%2</translation>
    </message>
    <message>
        <location line="+42"/>
        <source>Cannot restore: the on-demand recipe &apos;%1&apos; is held by a preview of an open panel; close the panel first</source>
        <translation>無法還原：隨需配方「%1」正由某個已開啟面板的預覽使用；請先關閉該面板</translation>
    </message>
    <message>
        <location line="+63"/>
        <source>Cannot undo: protected outputs would lose an input this step removes: %1</source>
        <translation>無法復原：受保護的輸出將失去此步驟要刪除的輸入：%1</translation>
    </message>
    <message>
        <location line="+123"/>
        <source>no loaded dataset carries its input series</source>
        <translation>已載入的資料集中沒有其輸入序列</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>its input series are carried by several loaded recordings; load only the one it was made for, or re-apply the rule</source>
        <translation>其輸入序列存在於多個已載入的錄製檔案中；請僅載入建立該規則時使用的檔案，或重新套用規則</translation>
    </message>
    <message>
        <location line="+12"/>
        <location line="+22"/>
        <source>Could not restore marker generator &apos;%1&apos;: %2</source>
        <translation>無法還原標記產生器「%1」：%2</translation>
    </message>
    <message>
        <location line="-9"/>
        <source>Could not restore marker generator &apos;%1&apos;: another binding of this rule, saved with different settings, resolves to the same dataset; only the first is kept</source>
        <translation>無法還原標記產生器「%1」：此規則以不同設定儲存的另一綁定解析至同一資料集；僅保留第一個</translation>
    </message>
    <message>
        <location line="+29"/>
        <location line="+14"/>
        <source>Could not restore on-demand recipe &apos;%1&apos;: %2</source>
        <translation>無法還原隨需配方「%1」：%2</translation>
    </message>
</context>
<context>
    <name>DiagnosticsDialog</name>
    <message>
        <location filename="../src/ui/DiagnosticsDialog.ui" line="+16"/>
        <source>Info</source>
        <translation>資訊</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Warning</source>
        <translation>警告</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Show only diagnostics from one source</source>
        <translation>僅顯示指定來源的診斷資訊</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Filter messages...</source>
        <translation>篩選訊息…</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Clear</source>
        <translation>清除</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Discard all recorded diagnostics</source>
        <translation>清除全部診斷記錄</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Time</source>
        <translation>時間</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Severity</source>
        <translation>嚴重性</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Source</source>
        <translation>來源</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Message</source>
        <translation>訊息</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Select a row to read the full message</source>
        <translation>選取一列以閱讀完整訊息</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Copy</source>
        <translation>複製</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Copy the selected message to the clipboard</source>
        <translation>將選取的訊息複製到剪貼簿</translation>
    </message>
</context>
<context>
    <name>Dialog</name>
    <message>
        <location filename="../../pj_widgets/src/Dialog.ui" line="+49"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>DockToolbar</name>
    <message>
        <location filename="../../pj_plotting/widget/src/DockToolbar.ui" line="+91"/>
        <source>...</source>
        <translation>...</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Plot name</source>
        <translation>圖表名稱</translation>
    </message>
    <message>
        <location line="+87"/>
        <source>Split horizontally</source>
        <translation>水平分割</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Split vertically</source>
        <translation>垂直分割</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Fullscreen</source>
        <translation>全螢幕</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Close Plot Area</source>
        <translation>關閉繪圖區</translation>
    </message>
</context>
<context>
    <name>FilterEditorPanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/FilterEditorPanel.ui" line="+6"/>
        <source>Filter Editor</source>
        <translation>濾波器編輯器</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>&lt;span style=&quot;font-weight:600;&quot;&gt;Preview&lt;/span&gt;</source>
        <translation>&lt;span style=&quot;font-weight:600;&quot;&gt;預覽&lt;/span&gt;</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>AutoZoom</source>
        <translation>自動縮放</translation>
    </message>
    <message>
        <location line="+45"/>
        <source>&lt;span style=&quot;font-weight:600;&quot;&gt;Source curve:&lt;/span&gt;</source>
        <translation>&lt;span style=&quot;font-weight:600;&quot;&gt;來源曲線：&lt;/span&gt;</translation>
    </message>
    <message>
        <location line="+45"/>
        <source>Alias:</source>
        <translation>別名：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Name of the filtered output series (editable)</source>
        <translation>濾波後的輸出序列名稱（可編輯）</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>&lt;span style=&quot;font-weight:600;&quot;&gt;Transform:&lt;/span&gt;</source>
        <translation>&lt;span style=&quot;font-weight:600;&quot;&gt;轉換：&lt;/span&gt;</translation>
    </message>
    <message>
        <location line="+93"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Save</source>
        <translation>儲存</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Generate time series</source>
        <translation>產生時間序列</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Apply the filter and add the result as a new persistent series in the datastore and curve tree</source>
        <translation>套用濾波器，並將結果新增為資料儲存區及曲線樹中的常駐序列</translation>
    </message>
</context>
<context>
    <name>LayoutResources</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layout_resources.cpp" line="+78"/>
        <source>robot model reference &apos;%1&apos; is relative, but the layout has no location to resolve it against</source>
        <translation>機器人模型參照「%1」是相對路徑，但版面配置沒有可供解析的基準位置</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>robot model reference &apos;%1&apos; is a local file, which a web-hosted layout cannot use</source>
        <translation>機器人模型參照「%1」是本機檔案，網路託管的版面配置無法使用</translation>
    </message>
    <message>
        <location line="+55"/>
        <source>a robot model&apos;s package_url_roots must be a JSON object mapping package names to http(s) or file URLs</source>
        <translation>機器人模型的 package_url_roots 必須是將套件名稱對應至 http(s) 或 file URL 的 JSON 物件</translation>
    </message>
</context>
<context>
    <name>LayoutXml</name>
    <message>
        <location filename="../src/LayoutXml.cpp" line="+96"/>
        <source>Data source &apos;%1&apos; has no web location to load from.</source>
        <translation>資料來源「%1」沒有可供載入的網路位置。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The layout names a data source without a filename.</source>
        <translation>版面配置中有資料來源未指定檔案名稱。</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Data source &apos;%1&apos; is a file on a local machine, which a web layout cannot open.</source>
        <translation>資料來源「%1」是本機檔案，網路託管的版面配置無法開啟。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Data source &apos;%1&apos; is not an http(s) URL.</source>
        <translation>資料來源「%1」不是 http(s) URL。</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Data source &apos;%1&apos; does not name a file.</source>
        <translation>資料來源「%1」未指定檔案。</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>The layout names a streaming source without an id.</source>
        <translation>版面配置中有串流資料來源未指定 ID。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The layout names streaming source &apos;%1&apos; more than once.</source>
        <translation>版面配置多次指定了串流資料來源「%1」。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Streaming source &apos;%1&apos; does not name its plugin.</source>
        <translation>串流資料來源「%1」未指定外掛程式。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Streaming source &apos;%1&apos; has no plugin configuration.</source>
        <translation>串流資料來源「%1」沒有外掛程式設定。</translation>
    </message>
    <message>
        <location line="+20"/>
        <location line="+45"/>
        <source>The layout records its streaming sources more than once.</source>
        <translation>版面配置重複記錄了串流資料來源。</translation>
    </message>
    <message>
        <location line="-27"/>
        <source>Streaming source &apos;%1&apos; names more than one plugin.</source>
        <translation>串流資料來源「%1」指定了多個外掛程式。</translation>
    </message>
    <message>
        <location line="+81"/>
        <source>&apos;%1&apos; is not a valid PJ4 layout: %2 (line %3, col %4)</source>
        <translation>「%1」不是有效的 PJ4 版面配置：%2（第 %3 行，第 %4 欄）</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>&apos;%1&apos;, which the source&apos;s plugin reads, has no content fingerprint: the file changed since it was picked. Open the source again.</source>
        <translation>資料來源外掛讀取的「%1」沒有內容指紋：該檔案在選取後已變更。請重新開啟資料來源。</translation>
    </message>
</context>
<context>
    <name>LeftPanel</name>
    <message>
        <location filename="../src/ui/LeftPanel.ui" line="+31"/>
        <source>Sources</source>
        <translation>資料來源</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Stream</source>
        <translation>串流資料</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Cloud</source>
        <translation>雲端</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Recent layouts &amp; files</source>
        <translation>最近的版面配置和檔案</translation>
    </message>
    <message>
        <location line="+39"/>
        <source>Load a data file</source>
        <translation>載入資料檔案</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Reload previous data</source>
        <translation>重新載入先前的資料</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Streaming source</source>
        <translation>串流資料來源</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Start streaming</source>
        <translation>開始接收串流資料</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Pause streaming</source>
        <translation>暫停即時顯示（仍會接收資料）</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Clear streaming data points</source>
        <translation>清空串流資料點</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Record the subscribed topics of every active stream to an MCAP file</source>
        <translation>將每個作用中的資料串流中已訂閱的主題錄製為 MCAP 檔案</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>Recording: elapsed time, bytes written, and how many messages were dropped because the disk could not keep up</source>
        <translation>錄製狀態：已用時間、已寫入位元組數，以及磁碟寫入速度不足導致的訊息丟棄數</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Streaming buffer length (seconds)</source>
        <translation>串流資料緩衝時長（秒）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source> sec</source>
        <translation> 秒</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Streaming buffer (seconds)</source>
        <translation>串流資料緩衝（秒）</translation>
    </message>
    <message>
        <location line="+29"/>
        <source>Cloud source</source>
        <translation>雲端資料來源</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Open cloud browser</source>
        <translation>開啟雲端瀏覽器</translation>
    </message>
</context>
<context>
    <name>LogView</name>
    <message>
        <location filename="../../pj_log/widget/src/LogView.ui" line="+63"/>
        <source>Debug</source>
        <translation>除錯</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Info</source>
        <translation>資訊</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Warn</source>
        <translation>警告</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Fatal</source>
        <translation>致命</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Filter sources...</source>
        <translation>篩選來源…</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Filter categories...</source>
        <translation>篩選類別…</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Filter messages...</source>
        <translation>篩選訊息…</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Topics</source>
        <translation>主題</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Choose which topics to show</source>
        <translation>選擇要顯示的主題</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Show the entries after the playhead, greyed</source>
        <translation>以灰色顯示播放位置之後的記錄</translation>
    </message>
    <message>
        <location line="+78"/>
        <source>Select a row to read the full entry</source>
        <translation>選取一列以查看完整記錄</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Copy the selected entry to the clipboard</source>
        <translation>將所選記錄複製到剪貼簿</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Drop a log topic here</source>
        <translation>將日誌主題拖曳至此</translation>
    </message>
</context>
<context>
    <name>MainWindow</name>
    <message>
        <location filename="../src/MainWindow.ui" line="+307"/>
        <source>Extensions Marketplace…</source>
        <translation>擴充功能市場…</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Presets…</source>
        <translation>預設集…</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Quit</source>
        <translation>結束</translation>
    </message>
</context>
<context>
    <name>MarketplaceWindow</name>
    <message>
        <location filename="../../pj_marketplace/src/ui/marketplace_window.ui" line="+27"/>
        <source>Data Sources</source>
        <translation>資料來源</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Extensions that load data from files</source>
        <translation>用於從檔案載入資料的擴充功能</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Data Streamers</source>
        <translation>串流資料來源</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Extensions that stream data continuously</source>
        <translation>用於持續接收串流資料的擴充功能</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Parsers</source>
        <translation>解析器</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Extensions that decode byte blobs into fields</source>
        <translation>用於將二進位資料解碼為欄位的擴充功能</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Toolboxes</source>
        <translation>工具箱</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Extensions that add a tool with its own GUI</source>
        <translation>提供獨立圖形介面工具的擴充功能</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Installed only</source>
        <translation>僅已安裝</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Show only extensions that are already installed</source>
        <translation>僅顯示已安裝的擴充功能</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Search extensions...</source>
        <translation>搜尋擴充功能…</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Install local...</source>
        <translation>從本機安裝…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Install a plugin from a local ZIP. The archive is not from the registry, so its origin cannot be verified — only that it holds a loadable plugin. Replacing an already-installed extension takes effect on the next restart, unless the archive holds exactly what is already installed, which changes nothing.</source>
        <translation>從本機 ZIP 壓縮檔安裝外掛程式。壓縮檔並非來自擴充功能清單，因此無法驗證其來源，只能檢查其中的外掛程式是否能夠載入。取代已安裝的擴充功能將在下次重新啟動時生效；如果壓縮檔內容與已安裝版本完全相同，則不會發生變化。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Update All</source>
        <translation>全部更新</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Update every installed extension that has a newer version available</source>
        <translation>更新所有有新版本可用的已安裝擴充功能</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Plugin settings — open Preferences ▸ Plugins</source>
        <translation>外掛程式設定：開啟「偏好設定 ▸ 外掛程式」</translation>
    </message>
    <message>
        <location line="+95"/>
        <source>Details</source>
        <translation>詳細資料</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Show marketplace diagnostics</source>
        <translation>顯示擴充功能市場診斷資訊</translation>
    </message>
</context>
<context>
    <name>McpJobsDialog</name>
    <message>
        <location filename="../src/ui/McpJobsDialog.ui" line="+32"/>
        <source>No AI agent is running anything.</source>
        <translation>目前沒有 AI 代理程式在執行任務。</translation>
    </message>
</context>
<context>
    <name>PJ::AboutDialog</name>
    <message>
        <location filename="../src/ui/AboutDialog.cpp" line="+46"/>
        <source>About PlotJuggler</source>
        <translation>關於 PlotJuggler</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Version %1</source>
        <translation>版本 %1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Browser build: GNU GPL v3. PlotJuggler&apos;s source: MPL 2.0</source>
        <translation>瀏覽器版：GNU GPL v3。PlotJuggler 原始碼：MPL 2.0</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Third-party licences</source>
        <translation>第三方授權條款</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Source code</source>
        <translation>原始碼</translation>
    </message>
</context>
<context>
    <name>PJ::BatchLoadDialog</name>
    <message>
        <location filename="../src/ui/BatchLoadDialog.cpp" line="+34"/>
        <source>Load Data</source>
        <translation>載入資料</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Loading %1 files.</source>
        <translation>正在載入 %1 個檔案。</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>%1 files (%2):</source>
        <translation>%1 檔案（%2 個）：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Show all</source>
        <translation>全部顯示</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Show first</source>
        <translation>每種格式只顯示一次</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Skip</source>
        <translation>略過</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Every file shows its loader&apos;s dialog.</source>
        <translation>每個檔案都會顯示其載入器的設定對話方塊。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The first file of each format shows its dialog; the others reuse its settings.</source>
        <translation>每種格式只為第一個檔案顯示對話方塊，其餘檔案沿用該設定。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Every file uses its format&apos;s last settings; a format never configured still asks.</source>
        <translation>每個檔案使用其格式上次的設定。從未設定的格式仍會詢問。</translation>
    </message>
</context>
<context>
    <name>PJ::BuiltinFilters</name>
    <message>
        <location filename="../../pj_plotting/widget/src/BuiltinFilterPresentation.cpp" line="+15"/>
        <source>None</source>
        <translation>無</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pass-through (no change).</source>
        <translation>直接輸出（不變更數值）。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Absolute</source>
        <translation>絕對值</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Absolute value |y|.</source>
        <translation>絕對值 |y|。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Scale</source>
        <translation>縮放</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Affine scale + offset, with a time shift.</source>
        <translation>仿射縮放與偏移，並可調整時間位移。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Offset</source>
        <translation>偏移</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Time offset</source>
        <translation>時間偏移</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Derivative</source>
        <translation>微分</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Rate of change dv/dt.</source>
        <translation>變化率 dv/dt。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Use fixed Δt</source>
        <translation>使用固定 Δt</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Fixed Δt</source>
        <translation>固定 Δt</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Integral</source>
        <translation>積分</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Running trapezoidal integral of y over time.</source>
        <translation>使用梯形法累計計算 y 對時間的積分。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Moving Average</source>
        <translation>移動平均</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Boxcar moving average.</source>
        <translation>矩形視窗移動平均。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Window</source>
        <translation>視窗長度</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Center timestamp</source>
        <translation>時間戳記置中</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Moving Root Mean Squared</source>
        <translation>移動均方根</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Moving RMS over a window.</source>
        <translation>計算視窗內的移動均方根。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Moving Variance / Stdev</source>
        <translation>移動變異數 / 標準差</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Moving variance or standard deviation.</source>
        <translation>計算移動變異數或標準差。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Standard deviation</source>
        <translation>標準差</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Outlier Removal</source>
        <translation>離群值剔除</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Drop single-sample spikes.</source>
        <translation>移除僅出現在單一取樣點的尖峰。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Factor</source>
        <translation>系數</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Samples Counter</source>
        <translation>取樣點計數器</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Count of samples in a trailing time window.</source>
        <translation>計算截至目前時間的移動視窗內取樣點數。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Binary Filter</source>
        <translation>二值濾波</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Boolean 0/1 predicate over the value.</source>
        <translation>依條件將數值轉換為 0 或 1。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Comparison</source>
        <translation>比較條件</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>== a</source>
        <translation>== a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&lt; a</source>
        <translation>&lt; a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&lt;= a</source>
        <translation>&lt;= a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&gt; a</source>
        <translation>&gt; a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&gt;= a</source>
        <translation>&gt;= a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>in [a, b]</source>
        <translation>位於 [a, b] 內</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Threshold a</source>
        <translation>閾值 a</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Threshold b</source>
        <translation>閾值 b</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Tolerance (==)</source>
        <translation>容許誤差（==）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Time Since Previous</source>
        <translation>距上一個取樣點的時間</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Δt between consecutive samples (seconds).</source>
        <translation>相鄰取樣點之間的 Δt（秒）。</translation>
    </message>
</context>
<context>
    <name>PJ::CalendarWidget</name>
    <message>
        <location filename="../../pj_widgets/src/DateRangePicker.cpp" line="+284"/>
        <source>Mon</source>
        <translation>週一</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Tue</source>
        <translation>週二</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Wed</source>
        <translation>週三</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Thu</source>
        <translation>週四</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Fri</source>
        <translation>週五</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Sat</source>
        <translation>週六</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Sun</source>
        <translation>週日</translation>
    </message>
</context>
<context>
    <name>PJ::Colormap</name>
    <message>
        <location filename="../../pj_widgets/src/Colormap.cpp" line="+165"/>
        <location line="+8"/>
        <source>Turbo</source>
        <translation>Turbo</translation>
    </message>
    <message>
        <location line="-6"/>
        <source>Viridis</source>
        <translation>Viridis</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Plasma</source>
        <translation>Plasma</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Grayscale</source>
        <translation>灰階</translation>
    </message>
</context>
<context>
    <name>PJ::CredentialsEditor</name>
    <message>
        <location filename="../../pj_widgets/src/CredentialsEditor.cpp" line="+64"/>
        <source>Browse...</source>
        <translation>瀏覽…</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Certificate:</source>
        <translation>憑證：</translation>
    </message>
    <message>
        <location line="+11"/>
        <location line="+17"/>
        <source>Show</source>
        <translation>顯示</translation>
    </message>
    <message>
        <location line="-9"/>
        <source>API Key:</source>
        <translation>API 金鑰：</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Allow insecure / plaintext connection</source>
        <translation>允許不安全或明文連線</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Hide</source>
        <translation>隱藏</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Select certificate</source>
        <translation>選擇憑證</translation>
    </message>
</context>
<context>
    <name>PJ::CurveEditor</name>
    <message>
        <location filename="../../pj_plotting/widget/src/CurveEditor.cpp" line="+235"/>
        <source>Clear all curves</source>
        <translation>清除所有曲線</translation>
    </message>
    <message>
        <location line="+213"/>
        <source>Dataset markers</source>
        <translation>資料集標記</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Global markers</source>
        <translation>全域標記</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>%1 — %2</source>
        <translation>%1 — %2</translation>
    </message>
    <message>
        <location line="+29"/>
        <source>Toggle curve visibility</source>
        <translation>顯示或隱藏曲線</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Toggle marker visibility</source>
        <translation>顯示或隱藏標記</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Remove this curve from its plot</source>
        <translation>從圖表中移除此曲線</translation>
    </message>
    <message>
        <location line="+58"/>
        <source>Show or hide this dataset&apos;s markers on this plot</source>
        <translation>在此圖表中顯示或隱藏此資料集的標記</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Show or hide this dataset&apos;s global markers on this plot</source>
        <translation>在此圖表中顯示或隱藏此資料集的全域標記</translation>
    </message>
</context>
<context>
    <name>PJ::CurveListPanel</name>
    <message>
        <location filename="../src/ui/CurveListPanel.cpp" line="+278"/>
        <source>Show Values</source>
        <translation>顯示數值</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Preserve Topic Name</source>
        <translation>保留主題名稱</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Remove all Datasets</source>
        <translation>移除全部資料集</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>No series match the current search or type filters.</source>
        <translation>沒有符合目前搜尋條件或型別篩選的序列。</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Delete</source>
        <translation>刪除</translation>
    </message>
    <message>
        <location line="+98"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Description:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;說明：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Unit:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;單位：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Not subscribed. Drop it into a view to start streaming.</source>
        <translation>尚未訂閱。拖入檢視即可開始接收串流資料。</translation>
    </message>
    <message>
        <location line="+9"/>
        <location line="+19"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Type:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;型別：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="-17"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Messages:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;訊息數：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Samples:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;取樣數：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+28"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Topics:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;主題數：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>&lt;span style=&quot;font-weight:600&quot;&gt;Loader metadata:&lt;/span&gt; %1</source>
        <translation>&lt;span style=&quot;font-weight:600&quot;&gt;載入器中繼資料：&lt;/span&gt; %1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Right-click for Info…</source>
        <translation>右鍵查看資訊…</translation>
    </message>
    <message>
        <location line="+104"/>
        <source>%1 topics were left out of the drag: no view can display them.</source>
        <translation>拖曳時已跳過 %1 個主題：沒有檢視能夠顯示它們。</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>&quot;%1&quot; was left out of the drag: no view can display it.</source>
        <translation>拖曳時已跳過「%1」：沒有檢視能夠顯示它。</translation>
    </message>
    <message>
        <location line="+221"/>
        <source>Info</source>
        <translation>資訊</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Merge</source>
        <translation>合併</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Reload</source>
        <translation>重新載入</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Replace</source>
        <translation>取代</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Refresh derived</source>
        <translation>重新整理衍生標記</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Clear data points</source>
        <translation>清空資料點</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Remove</source>
        <translation>移除</translation>
    </message>
    <message>
        <location line="+57"/>
        <source>Stop forced streaming</source>
        <translation>停止強制接收串流資料</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Force topic streaming</source>
        <translation>強制接收主題串流資料</translation>
    </message>
    <message>
        <location line="+109"/>
        <source>Dataset %1</source>
        <translation>資料集 %1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Created by %1 · dataset %2</source>
        <translation>由 %1 建立 · 資料集 %2</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Created by %1</source>
        <translation>由 %1 建立</translation>
    </message>
    <message>
        <location line="+45"/>
        <source>Computing; the result shown is %1 s behind</source>
        <translation>正在計算；顯示的結果落後 %1 s</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Computing</source>
        <translation>正在計算</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Missing input</source>
        <translation>缺少輸入</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Missing input: %1</source>
        <translation>缺少輸入：%1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Error: %1</source>
        <translation>錯誤：%1</translation>
    </message>
    <message>
        <location line="+46"/>
        <source>Pinned at %1 s</source>
        <translation>固定於 %1 s</translation>
    </message>
    <message>
        <location line="+38"/>
        <source>Read-only</source>
        <translation>唯讀</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Created by %1; read-only</source>
        <translation>由 %1 建立；唯讀</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Edit the selected custom topic</source>
        <translation>編輯選取的自訂主題</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>View the formula (read-only)</source>
        <translation>檢視公式（唯讀）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>View the formula (created by %1; read-only)</source>
        <translation>檢視公式（由 %1 建立；唯讀）</translation>
    </message>
</context>
<context>
    <name>PJ::CurveTreeView</name>
    <message>
        <location filename="../../pj_widgets/src/CurveTreeView.cpp" line="+396"/>
        <source>Name</source>
        <translation>名稱</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Value</source>
        <translation>值</translation>
    </message>
    <message>
        <location line="+963"/>
        <source>Stop loading and keep the data received so far</source>
        <translation>停止載入並保留已接收的資料</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Stop loading and discard the partial data</source>
        <translation>停止載入並丟棄已接收的資料</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>This source can stop but cannot discard partial data</source>
        <translation>此資料來源可以停止，但無法丟棄已接收的資料</translation>
    </message>
</context>
<context>
    <name>PJ::CustomWidgetConfigPanel</name>
    <message>
        <location filename="../src/ui/CustomWidgetConfigPanel.cpp" line="+202"/>
        <source>Custom Widget</source>
        <translation>自訂控制項</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>from %1</source>
        <translation>來自 %1</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>This widget has no inputs.</source>
        <translation>此控制項沒有輸入。</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Add series</source>
        <translation>新增序列</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Choose series</source>
        <translation>選擇序列</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>No series</source>
        <translation>沒有序列</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>pending</source>
        <translation>等待中</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Waiting for %1 to be loaded</source>
        <translation>正在等待載入 %1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Remove this series</source>
        <translation>移除此序列</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>No stored series.</source>
        <translation>沒有已儲存的序列。</translation>
    </message>
    <message>
        <location line="+160"/>
        <source>Series for %1</source>
        <translation>用於 %1 的序列</translation>
    </message>
    <message>
        <location line="+72"/>
        <source>No loaded series fits this input.</source>
        <translation>已載入的序列皆不適用於此輸入。</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Double-click a series to wire it.</source>
        <translation>按兩下序列以連接。</translation>
    </message>
</context>
<context>
    <name>PJ::CustomWidgetController</name>
    <message>
        <location filename="../src/CustomWidgetController.cpp" line="+116"/>
        <source>The record of the custom widgets active in a previous run could not be read: %1</source>
        <translation>無法讀取上次執行時處於使用中狀態的自訂控制項記錄：%1</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>PlotJuggler did not shut down cleanly last time while these custom widgets were active: %1.</source>
        <translation>PlotJuggler 上次未正常關閉，當時以下自訂控制項處於使用中狀態：%1。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Custom widgets</source>
        <translation>自訂控制項</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>PlotJuggler did not shut down cleanly last time while these custom widgets were active:

%1

Disable them? Their panels will show a placeholder, and they can be enabled again in the Marketplace.</source>
        <translation>PlotJuggler 上次未正常關閉，當時以下自訂控制項處於使用中狀態：

%1

是否停用這些控制項？其面板將顯示預留位置，您可以在擴充功能市場中重新啟用它們。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Disable</source>
        <translation>停用</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Keep</source>
        <translation>保留</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Disabled custom widget plugins: %1</source>
        <translation>已停用的自訂控制項外掛程式：%1</translation>
    </message>
</context>
<context>
    <name>PJ::CustomWidgetDockWidget</name>
    <message>
        <location filename="../../pj_custom_widgets/widget/src/CustomWidgetDockWidget.cpp" line="+92"/>
        <source>unknown exception</source>
        <translation>未知例外</translation>
    </message>
    <message>
        <location line="+123"/>
        <source>This widget was disabled after an error: %1</source>
        <translation>此控制項因發生錯誤而遭停用：%1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The widget %1/%2 was disabled after an error: %3</source>
        <translation>控制項 %1/%2 因發生錯誤而遭停用：%3</translation>
    </message>
    <message>
        <location line="+82"/>
        <source>The widget %1 is missing: its plugin is not installed.</source>
        <translation>缺少控制項 %1：尚未安裝其外掛程式。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>The widget %1 cannot run here: %2</source>
        <translation>控制項 %1 無法在此執行：%2</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>The widget %1 is missing: the installed plugin has no such widget.</source>
        <translation>缺少控制項 %1：已安裝的外掛程式中沒有此控制項。</translation>
    </message>
    <message>
        <location line="+17"/>
        <location line="+7"/>
        <source>The widget %1 could not be created: %2</source>
        <translation>無法建立控制項 %1：%2</translation>
    </message>
    <message>
        <location line="+50"/>
        <source>The widget %1 rejected its saved settings.</source>
        <translation>控制項 %1 拒絕了已儲存的設定。</translation>
    </message>
    <message>
        <location line="+31"/>
        <source>Settings rejected: %1</source>
        <translation>設定遭拒：%1</translation>
    </message>
    <message>
        <location line="+85"/>
        <source>its inputs could not be read: %1</source>
        <translation>無法讀取其輸入：%1</translation>
    </message>
    <message>
        <location line="+165"/>
        <source>number</source>
        <translation>數值</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>text</source>
        <translation>文字</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>object</source>
        <translation>物件</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>No input of this widget takes a %1 series.</source>
        <translation>此控制項沒有可接受 %1 序列的輸入。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Its inputs take: %1.</source>
        <translation>其輸入接受：%1。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Series not accepted</source>
        <translation>不接受此序列</translation>
    </message>
</context>
<context>
    <name>PJ::CustomWidgetPickerMenu</name>
    <message>
        <location filename="../src/ui/CustomWidgetPickerMenu.cpp" line="+80"/>
        <source>No custom widgets installed.</source>
        <translation>未安裝自訂元件。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>%1 (from %2)</source>
        <translation>%1（來自 %2）</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>%1/%2</source>
        <translation>%1/%2</translation>
    </message>
</context>
<context>
    <name>PJ::DatasetInfoDialog</name>
    <message>
        <location filename="../src/ui/DatasetInfoDialog.cpp" line="+97"/>
        <source>Dataset Info</source>
        <translation>資料集資訊</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Name</source>
        <translation>名稱</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Provenance</source>
        <translation>來源資訊</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Provider</source>
        <translation>提供者</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Identity</source>
        <translation>識別資訊</translation>
    </message>
    <message>
        <location line="+6"/>
        <location line="+4"/>
        <source>Descriptor</source>
        <translation>描述資訊</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Loader metadata</source>
        <translation>載入器中繼資料</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Loader metadata (%1)</source>
        <translation>載入器中繼資料（%1）</translation>
    </message>
</context>
<context>
    <name>PJ::DateRangePicker</name>
    <message>
        <location filename="../../pj_widgets/src/DateRangePicker.cpp" line="+537"/>
        <source>All</source>
        <translation>全部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Past 24h</source>
        <translation>過去 24 小時</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Last 7 Days</source>
        <translation>最近 7 天</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Last Month</source>
        <translation>最近一個月</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Custom</source>
        <translation>自訂</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pick a custom date range</source>
        <translation>選擇自訂日期範圍</translation>
    </message>
    <message>
        <location line="+83"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>PJ::DepthImageLayer</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/layers/depth_image_layer.cpp" line="+57"/>
        <source>Invert colormap</source>
        <translation>反轉色彩對映</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Colormap</source>
        <translation>色彩對映</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Near</source>
        <translation>近端</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Far</source>
        <translation>遠端</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Auto-fit range</source>
        <translation>自動調整範圍</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Set Near/Far from the current frame&apos;s depth distribution (2–98%)</source>
        <translation>根據目前影格的深度分布（第 2–98 百分位）設定近端和遠端</translation>
    </message>
</context>
<context>
    <name>PJ::DiagnosticsDialog</name>
    <message>
        <location filename="../src/ui/DiagnosticsDialog.cpp" line="+56"/>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Warning</source>
        <translation>警告</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Info</source>
        <translation>資訊</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Diagnostics</source>
        <translation>診斷資訊</translation>
    </message>
    <message>
        <location line="+130"/>
        <source>All sources</source>
        <translation>全部來源</translation>
    </message>
</context>
<context>
    <name>PJ::DockWidget</name>
    <message>
        <location filename="../../pj_plotting/widget/src/DockWidget.cpp" line="+499"/>
        <source>&quot;%1&quot; cannot be displayed on its own, but a plugin panel can read it.</source>
        <translation>「%1」無法單獨顯示，但外掛程式面板可以讀取它。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>%1 topics cannot be displayed on their own, but a plugin panel can read them.</source>
        <translation>%1 個主題無法單獨顯示，但外掛程式面板可以讀取它們。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>This topic is shown by a Custom Widget. Create one in this panel first.</source>
        <translation>此主題由自訂控制項顯示。請先在此面板中建立一個自訂控制項。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>%1 topics are shown by a Custom Widget. Create one in this panel first.</source>
        <translation>%1 個主題由自訂控制項顯示。請先在此面板中建立一個自訂控制項。</translation>
    </message>
    <message>
        <location line="+528"/>
        <source>Close Settings</source>
        <translation>關閉設定</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Open Settings</source>
        <translation>開啟設定</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Copy</source>
        <translation>複製</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Paste</source>
        <translation>貼上</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Split Horizontally</source>
        <translation>水平分割</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Split Vertically</source>
        <translation>垂直分割</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Clear</source>
        <translation>清除</translation>
    </message>
</context>
<context>
    <name>PJ::ExtensionManager</name>
    <message>
        <location filename="../../pj_marketplace/src/core/ExtensionManager.cpp" line="+889"/>
        <source>Not available for this platform (%1)</source>
        <translation>不適用於此平台（%1）</translation>
    </message>
</context>
<context>
    <name>PJ::FileDialog</name>
    <message>
        <location filename="../../pj_widgets/src/FileDialog.cpp" line="+172"/>
        <source>Replace file?</source>
        <translation>取代檔案？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>%1 already exists. Do you want to replace it?</source>
        <translation>%1 已存在。要取代它嗎？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Replace</source>
        <translation>取代</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Open File</source>
        <translation>開啟檔案</translation>
    </message>
    <message>
        <location line="+145"/>
        <source>The folder %1 is not responding, showing your home folder instead.</source>
        <translation>資料夾 %1 沒有回應，改為顯示您的家目錄。</translation>
    </message>
</context>
<context>
    <name>PJ::FileLoader</name>
    <message>
        <location filename="../src/FileLoader.cpp" line="+811"/>
        <source>Plugin &apos;%1&apos;: saveConfig failed: %2 — layout save will skip plugin config</source>
        <translation>外掛程式「%1」：saveConfig 失敗：%2；儲存版面配置時將跳過外掛程式設定</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Plugin &apos;%1&apos; loaded no data</source>
        <translation>外掛「%1」未載入任何資料</translation>
    </message>
    <message>
        <location line="+154"/>
        <source>The browser can no longer read &apos;%1&apos;: it changed or was removed on disk since it was opened. Data loaded from it may be incomplete; open it again to reload it.</source>
        <translation>瀏覽器已無法讀取「%1」：檔案開啟後已在磁碟上變更或刪除。從中載入的資料可能不完整；請重新開啟檔案以重新載入。</translation>
    </message>
    <message>
        <location line="+35"/>
        <location line="+1"/>
        <source>Load Data</source>
        <translation>載入資料</translation>
    </message>
    <message>
        <location line="+133"/>
        <location line="+3"/>
        <source>Replace Data</source>
        <translation>取代資料</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>Could not stage the selected file.</source>
        <translation>無法暫存選取的檔案。</translation>
    </message>
    <message>
        <location line="+120"/>
        <source>File has no extension; cannot pick a plugin.</source>
        <translation>檔案沒有副檔名，無法選擇外掛程式。</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>No DataSource plugin handles %1 files. Install one from the Marketplace.</source>
        <translation>沒有可處理 %1 檔案的資料來源外掛程式。請從擴充功能市場安裝。</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>(unspecified)</source>
        <translation>（未指定）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The layout requires DataSource plugin &apos;%1&apos;, but it is not installed for %2 files.</source>
        <translation>此版面配置需要資料來源外掛程式「%1」，但尚未安裝用於處理 %2 檔案的該外掛程式。</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>DataSource plugin &apos;%1&apos; is no longer installed for %2 files.</source>
        <translation>用於開啟 %2 檔案的資料來源外掛程式「%1」已解除安裝。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>%1 installed plugins open %2 files; &apos;%3&apos; loaded &apos;%4&apos;.</source>
        <translation>已安裝的外掛程式中有 %1 個可以開啟 %2 檔案。「%4」由「%3」載入。</translation>
    </message>
    <message>
        <location line="+23"/>
        <location line="+508"/>
        <source>Plugin &apos;%1&apos;: createHandle failed.</source>
        <translation>外掛程式「%1」：createHandle 失敗。</translation>
    </message>
    <message>
        <location line="-491"/>
        <source>Could not create the time domain for %1.</source>
        <translation>無法為 %1 建立時間域。</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Replacement target dataset %1 no longer exists.</source>
        <translation>要取代的目標資料集 %1 已不存在。</translation>
    </message>
    <message>
        <location line="+68"/>
        <location line="+389"/>
        <source>createDataset failed: %1</source>
        <translation>createDataset 失敗：%1</translation>
    </message>
    <message>
        <location line="-354"/>
        <location line="+386"/>
        <source>Plugin &apos;%1&apos;: %2</source>
        <translation>外掛程式「%1」：%2</translation>
    </message>
    <message>
        <location line="-359"/>
        <source>Plugin &apos;%1&apos;: the saved configuration is not a JSON object and cannot be replayed.</source>
        <translation>外掛程式「%1」：已儲存的組態不是 JSON 物件，無法重新套用。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Plugin &apos;%1&apos; rejected the layout&apos;s saved configuration: %2</source>
        <translation>外掛程式「%1」拒絕了版面配置中儲存的設定：%2</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Layout preset rejected by &apos;%1&apos;: %2 — falling back to dialog</source>
        <translation>「%1」拒絕了版面配置預設集：%2；將改為顯示設定對話方塊</translation>
    </message>
    <message>
        <location line="+20"/>
        <location line="+328"/>
        <source>Plugin &apos;%1&apos;: loadConfig failed: %2</source>
        <translation>外掛程式「%1」：loadConfig 失敗：%2</translation>
    </message>
    <message>
        <location line="-283"/>
        <source>Plugin contract violation: %1. Reinstall the plugin from the Marketplace.</source>
        <translation>外掛程式介面契約違規：%1。請從擴充功能市場重新安裝此外掛程式。</translation>
    </message>
    <message>
        <location line="+32"/>
        <source>Plugin &apos;%1&apos;: loadConfig (post-dialog) failed: %2</source>
        <translation>外掛程式「%1」：對話方塊關閉後 loadConfig 失敗：%2</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Load cancelled</source>
        <translation>載入已取消</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Cannot replace dataset %1: the selected configuration expands into %2 datasets.</source>
        <translation>無法取代資料集 %1：選取的設定會產生 %2 個資料集。</translation>
    </message>
    <message>
        <location line="+167"/>
        <source>Could not create the time domain for %1: %2</source>
        <translation>無法為 %1 建立時間域：%2</translation>
    </message>
    <message>
        <location line="+149"/>
        <location line="+307"/>
        <source>Plugin &apos;%1&apos;: start failed: %2</source>
        <translation>外掛程式「%1」：啟動失敗：%2</translation>
    </message>
    <message>
        <location line="-219"/>
        <location line="+326"/>
        <source>Loader metadata rejected: %1</source>
        <translation>載入器中繼資料被拒絕：%1</translation>
    </message>
    <message>
        <location line="-291"/>
        <location line="+176"/>
        <location line="+3"/>
        <source>Import discarded</source>
        <translation>匯入已丟棄</translation>
    </message>
    <message>
        <location line="-175"/>
        <source>All %1 entries of &apos;%2&apos; failed to load:
%3</source>
        <translation>「%2」的全部 %1 個條目均載入失敗：
%3</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>Cannot load &apos;%1&apos;: not a readable file.</source>
        <translation>無法載入「%1」：檔案不可讀。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>not a readable file.</source>
        <translation>不是可讀取的檔案。</translation>
    </message>
    <message>
        <location line="+157"/>
        <source>Plugin &apos;%1&apos;: derived-series replay failed: %2</source>
        <translation>外掛程式「%1」：衍生序列重播失敗：%2</translation>
    </message>
    <message>
        <location line="+136"/>
        <source>Could not load &apos;%1&apos;: %2</source>
        <translation>無法載入「%1」：%2</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>%1 loads failed</source>
        <translation>%1 項載入失敗</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Load failed</source>
        <translation>載入失敗</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>OK</source>
        <translation>確定</translation>
    </message>
</context>
<context>
    <name>PJ::FileSelectionService</name>
    <message>
        <location filename="../src/FileSelectionService.cpp" line="+81"/>
        <location line="+50"/>
        <source>Browser file staging is unavailable.</source>
        <translation>瀏覽器檔案暫存無法使用。</translation>
    </message>
    <message>
        <location line="-39"/>
        <source>The browser lost the picked file %1.</source>
        <translation>瀏覽器遺失了選取的檔案「%1」。</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>The browser could not read %1 (moved or changed since it was picked?).</source>
        <translation>瀏覽器無法讀取 %1（選取後檔案是否已移動或變更？）。</translation>
    </message>
</context>
<context>
    <name>PJ::FilterEditorPanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/FilterEditorPanel.cpp" line="+121"/>
        <location line="+335"/>
        <source>Apply</source>
        <translation>套用</translation>
    </message>
    <message>
        <location line="-331"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Warning: built-in filter definitions failed to load</source>
        <translation>警告：未能載入內建濾波器定義</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Copy parameters</source>
        <translation>複製參數</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Paste parameters</source>
        <translation>貼上參數</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Copy these parameters into all series</source>
        <translation>將這些參數複製到所有序列</translation>
    </message>
    <message>
        <location line="+92"/>
        <source>-- No Transform --</source>
        <translation>-- 無轉換 --</translation>
    </message>
    <message>
        <location line="+190"/>
        <source>Filter &apos;%1&apos; is not available</source>
        <translation>濾波器「%1」不可用</translation>
    </message>
    <message>
        <location line="+65"/>
        <source>Could not read filter parameters; using defaults</source>
        <translation>無法讀取濾波器參數；將使用預設值</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Pick a filter to copy</source>
        <translation>請選擇要複製的濾波器</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Filter copied</source>
        <translation>已複製濾波器</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Nothing to paste</source>
        <translation>沒有可貼上的內容</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Cannot paste filter &apos;%1&apos;</source>
        <translation>無法貼上濾波器「%1」</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Filter pasted</source>
        <translation>已貼上濾波器</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Pick a filter to copy to all series</source>
        <translation>請選擇要複製到所有序列的濾波器</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Copied to all %1 series</source>
        <translation>已複製到全部 %1 個序列</translation>
    </message>
    <message>
        <location line="+71"/>
        <location line="+42"/>
        <source>filtered</source>
        <translation>濾波結果</translation>
    </message>
    <message>
        <location line="+60"/>
        <source>Select at least one source curve</source>
        <translation>請至少選擇一條來源曲線</translation>
    </message>
    <message>
        <location line="+31"/>
        <source>remove %1: %2</source>
        <translation>移除 %1：%2</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Pick a filter to apply</source>
        <translation>請選擇要套用的濾波器</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>%1: filter &apos;%2&apos; is unavailable</source>
        <translation>%1：濾波器「%2」不可用</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>update %1: %2</source>
        <translation>更新 %1：%2</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>%1: %2</source>
        <translation>%1：%2</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>%1 filter(s) failed: %2</source>
        <translation>%1 個濾波器處理失敗：%2</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Nothing applied</source>
        <translation>未套用任何變更</translation>
    </message>
</context>
<context>
    <name>PJ::ImageLayer</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/layers/image_layer.cpp" line="+161"/>
        <source>Rectify</source>
        <translation>畸變校正</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Rectification is unavailable until an image with matching CameraInfo is decoded.</source>
        <translation>解碼具有相符 CameraInfo 的影像後才能進行畸變校正。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Rectification is unavailable: the image has no camera frame_id.</source>
        <translation>無法進行畸變校正：影像沒有相機 frame_id。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Rectification is unavailable: no CameraInfo matches this image&apos;s frame_id.</source>
        <translation>無法進行畸變校正：沒有與此影像的 frame_id 相符的 CameraInfo。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Rectification is unavailable: the matching CameraInfo has invalid intrinsics or image size.</source>
        <translation>無法進行畸變校正：相符的 CameraInfo 中的內部參數或影像尺寸無效。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Undistort the image using its matching CameraInfo. Turn off to show the raw image,
for example when the stream is already rectified.</source>
        <translation>使用相符的 CameraInfo 對影像進行畸變校正。關閉此選項可顯示原始影像，
例如當串流已經過校正時。</translation>
    </message>
</context>
<context>
    <name>PJ::LayerRowWidget</name>
    <message>
        <location filename="../../pj_widgets/src/LayerListView.cpp" line="+72"/>
        <source>Toggle layer visibility</source>
        <translation>顯示或隱藏圖層</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Remove this layer</source>
        <translation>移除此圖層</translation>
    </message>
</context>
<context>
    <name>PJ::LayoutDatasetDialog</name>
    <message>
        <location filename="../src/ui/LayoutDatasetDialog.cpp" line="+19"/>
        <source>Load Layout</source>
        <translation>載入版面配置</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Several loaded datasets fit the layout &quot;%1&quot;. Which ones should it show? Each checked dataset gets its own copy of the layout&apos;s tabs.</source>
        <translation>有多個已載入的資料集與版面配置「%1」相符。請選擇要顯示的資料集。每個勾選的資料集會各自取得一組分頁。</translation>
    </message>
</context>
<context>
    <name>PJ::LayoutImportBatch</name>
    <message>
        <location filename="../src/LayoutImportBatch.cpp" line="+131"/>
        <source>%1; the data source does not exist on disk</source>
        <translation>%1；磁碟上不存在此資料來源</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Layout&apos;s data source &apos;%1&apos; does not exist on disk and no provider could re-obtain it (%2).</source>
        <translation>版面配置的資料來源「%1」在磁碟上不存在，也沒有提供者能夠重新取得它（%2）。</translation>
    </message>
    <message>
        <location line="+47"/>
        <source>Layout source &apos;%1&apos; carries an invalid &lt;materialize&gt; record; falling back to the saved path.</source>
        <translation>版面配置資料來源「%1」包含無效的 &lt;materialize&gt; 記錄；將嘗試使用已儲存的路徑。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>invalid &lt;materialize&gt; record</source>
        <translation>無效的 &lt;materialize&gt; 記錄</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>another PlotJuggler instance is currently downloading this request; wait for it to finish and load the layout again</source>
        <translation>另一個 PlotJuggler 執行個體正在下載此要求的資料；請等待下載完成後重新載入版面配置</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Layout source &apos;%1&apos;: another PlotJuggler instance is currently downloading this request; wait for it to finish and load the layout again.</source>
        <translation>版面配置資料來源「%1」：另一個 PlotJuggler 執行個體正在下載此要求的資料；請等待下載完成後重新載入版面配置。</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>provider &apos;%1&apos; is unavailable: %2</source>
        <translation>提供者「%1」不可用：%2</translation>
    </message>
    <message>
        <location line="+4"/>
        <location line="+35"/>
        <source>Layout source &apos;%1&apos;: %2; falling back to the saved path.</source>
        <translation>版面配置資料來源「%1」：%2；將嘗試使用已儲存的路徑。</translation>
    </message>
    <message>
        <location line="-27"/>
        <source>provider returned no source identity</source>
        <translation>提供者未傳回資料來源識別</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Provider &apos;%1&apos; answered the query for layout source &apos;%2&apos; without a source identity.</source>
        <translation>提供者「%1」回應了版面配置資料來源「%2」的查詢，但未傳回資料來源識別。</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>provider &apos;%1&apos; could not resolve it: %2</source>
        <translation>提供者「%1」無法解析此資料來源：%2</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>no local path</source>
        <translation>沒有本機路徑</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>descriptor refused by provider</source>
        <translation>提供者拒絕了描述資訊</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Provider &apos;%1&apos; refused the import descriptor for &apos;%2&apos;%3</source>
        <translation>提供者「%1」拒絕了「%2」的匯入描述資訊%3</translation>
    </message>
    <message>
        <location line="+29"/>
        <source>provider cache verdict is inconsistent</source>
        <translation>提供者傳回的快取狀態不一致</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Provider &apos;%1&apos; reports layout source &apos;%2&apos; as materialized, but no file exists there.</source>
        <translation>提供者「%1」報告版面配置資料來源「%2」已下載到本機，但對應檔案不存在。</translation>
    </message>
    <message>
        <location line="+7"/>
        <location line="+222"/>
        <source>untrusted import origin</source>
        <translation>不受信任的匯入來源</translation>
    </message>
    <message>
        <location line="-221"/>
        <source>Layout source &apos;%1&apos; requires confirmation of an untrusted origin; refused in non-interactive mode. Connect to this server once in the provider toolbox to trust it.</source>
        <translation>版面配置資料來源「%1」需要確認是否信任其來源；非互動模式下已拒絕匯入。請先在提供者工具箱中連線此伺服器並確認信任。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>estimated size exceeds the transfer limit</source>
        <translation>預計大小超出傳輸限制</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Layout source &apos;%1&apos; estimates %2 bytes, above the configured limit of %3 bytes; refused in non-interactive mode.</source>
        <translation>版面配置資料來源「%1」的預計大小為 %2 位元組，超出了設定的 %3 位元組限制；非互動模式下已拒絕匯入。</translation>
    </message>
    <message>
        <location line="+73"/>
        <source>%1  (about %2)</source>
        <translation>%1  （約 %2）</translation>
    </message>
    <message>
        <location line="+90"/>
        <source>the loader rejected the file</source>
        <translation>載入器拒絕了此檔案</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>The loader rejected layout source &apos;%1&apos;.</source>
        <translation>載入器拒絕了版面配置資料來源「%1」。</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Cached copy of layout source &apos;%1&apos; failed to load%2; falling back to the provider.</source>
        <translation>版面配置資料來源「%1」的快取副本載入失敗%2；將嘗試從提供者重新取得。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source> and was removed</source>
        <translation>並已移除</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Layout source &apos;%1&apos; requires confirmation of an untrusted origin, which cannot be asked after the batch started. Connect to this server once in the provider toolbox to trust it.</source>
        <translation>版面配置資料來源「%1」需要確認是否信任其來源，但批次開始後無法再要求確認。請先在提供者工具箱中連線此伺服器並確認信任。</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>provider session unavailable</source>
        <translation>提供者工作階段不可用</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Import of layout source &apos;%1&apos; could not start: %2</source>
        <translation>無法開始匯入版面配置資料來源「%1」：%2</translation>
    </message>
    <message>
        <location line="+28"/>
        <source>Layout source &apos;%1&apos; imported as data only (no re-importable source record was attached).</source>
        <translation>版面配置資料來源「%1」僅匯入了資料，未附帶可用於再次匯入的資料來源記錄。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Import of layout source &apos;%1&apos; was cancelled.</source>
        <translation>已取消匯入版面配置資料來源「%1」。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Import of layout source &apos;%1&apos; failed: %2</source>
        <translation>匯入版面配置資料來源「%1」失敗：%2</translation>
    </message>
    <message>
        <location line="+66"/>
        <source>the stock load failed</source>
        <translation>常規載入失敗</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Loading layout source &apos;%1&apos; failed.</source>
        <translation>載入版面配置資料來源「%1」失敗。</translation>
    </message>
    <message>
        <location line="+67"/>
        <source>The cancelled layout import was removed, but the previous workspace could not be restored exactly.</source>
        <translation>已移除取消的版面配置匯入，但無法精確還原之前的工作區。</translation>
    </message>
</context>
<context>
    <name>PJ::LeftPanel</name>
    <message>
        <location filename="../src/ui/LeftPanel.cpp" line="+78"/>
        <source>(no recent layouts)</source>
        <translation>（沒有最近使用的版面配置）</translation>
    </message>
    <message>
        <location line="+4"/>
        <location line="+40"/>
        <source>Layouts</source>
        <translation>版面配置</translation>
    </message>
    <message>
        <location line="-33"/>
        <source>Stored in this browser; no source file bytes are retained.</source>
        <translation>儲存在目前瀏覽器中；不會保留來源檔案內容。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Clear recent layouts</source>
        <translation>清除最近使用的版面配置</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>(no recent files or layouts)</source>
        <translation>（沒有最近使用的檔案或版面配置）</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Files</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+70"/>
        <source>Clear streaming data points (%1)</source>
        <translation>清空串流資料點（%1）</translation>
    </message>
    <message>
        <location line="+77"/>
        <source>Resume streaming</source>
        <translation>恢復即時顯示</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Pause streaming</source>
        <translation>暫停即時顯示（仍會接收資料）</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Stop recording</source>
        <translation>停止錄製</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Record the subscribed topics of every active stream, one MCAP file per stream</source>
        <translation>錄製每個作用中的資料串流中已訂閱的主題，每個資料串流儲存為一個 MCAP 檔案</translation>
    </message>
    <message>
        <location line="+217"/>
        <source>(no cloud plugins)</source>
        <translation>（沒有雲端外掛程式）</translation>
    </message>
</context>
<context>
    <name>PJ::LoaderChoiceDialog</name>
    <message>
        <location filename="../src/ui/LoaderChoiceDialog.cpp" line="+19"/>
        <source>Load Data</source>
        <translation>載入資料</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Several plugins can open %1. Which one should load it?</source>
        <translation>有多個外掛程式可以開啟 %1。請選擇要使用的外掛程式。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Don&apos;t ask again for %1 files in this session</source>
        <translation>這次工作階段不再詢問 %1 檔案</translation>
    </message>
</context>
<context>
    <name>PJ::LogView</name>
    <message>
        <location filename="../../pj_log/widget/src/LogView.cpp" line="+332"/>
        <source>Show the entries after the playhead, greyed</source>
        <translation>以灰色顯示播放位置之後的記錄</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Hide the entries after the playhead</source>
        <translation>隱藏播放位置之後的記錄</translation>
    </message>
    <message>
        <location line="+128"/>
        <source>Time: %1</source>
        <translation>時間：%1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Stamp: %1</source>
        <translation>時間戳記：%1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Level: %1</source>
        <translation>層級：%1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Source: %1</source>
        <translation>來源：%1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Topic: %1</source>
        <translation>主題：%1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Category: %1</source>
        <translation>類別：%1</translation>
    </message>
</context>
<context>
    <name>PJ::MainWindow</name>
    <message>
        <location filename="../src/MainWindow.cpp" line="+525"/>
        <source>PlotJuggler 4 Layout (*.pj4.xml)</source>
        <translation>PlotJuggler 4 版面配置 (*.pj4.xml)</translation>
    </message>
    <message>
        <location line="+422"/>
        <source>Open Data File...</source>
        <translation>開啟資料檔案…</translation>
    </message>
    <message>
        <location line="+15"/>
        <location line="+7"/>
        <source>Load Layout...</source>
        <translation>載入版面配置…</translation>
    </message>
    <message>
        <location line="-6"/>
        <location line="+8"/>
        <source>Save Layout...</source>
        <translation>儲存版面配置…</translation>
    </message>
    <message>
        <location line="-5"/>
        <location line="+13"/>
        <source>Preferences...</source>
        <translation>偏好設定…</translation>
    </message>
    <message>
        <location line="-5"/>
        <source>Save Layout with Sources...</source>
        <translation>儲存版面配置及資料來源參照…</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>About PlotJuggler...</source>
        <translation>關於 PlotJuggler…</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Check for Updates...</source>
        <translation>檢查更新…</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Documentation</source>
        <translation>使用文件</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Report an Issue</source>
        <translation>回報問題</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Installed Extensions</source>
        <translation>已安裝的擴充功能</translation>
    </message>
    <message>
        <location line="+36"/>
        <source>A plugin failed to load.</source>
        <translation>有一個外掛程式載入失敗。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Plugin &apos;%1&apos; failed to load.</source>
        <translation>外掛程式「%1」載入失敗。</translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+7169"/>
        <location line="+230"/>
        <source>Details are in the notifications.</source>
        <translation>詳細資料請查看通知。</translation>
    </message>
    <message>
        <location line="-7365"/>
        <location line="+38"/>
        <source>This object topic cannot be displayed (type %1).</source>
        <translation>無法顯示此物件主題（型別為 %1）。</translation>
    </message>
    <message>
        <location line="-29"/>
        <source>This object topic cannot be displayed in a 3D view (type %1). The 3D view requires a registered parser that emits one of its supported canonical objects (PointCloud, CompressedPointCloud, OccupancyGrid, SceneEntities, or FrameTransforms).</source>
        <translation>無法在三維檢視中顯示此物件主題（類型為 %1）。三維檢視需要已註冊的剖析器將其轉換為支援的規範物件類型：PointCloud、CompressedPointCloud、OccupancyGrid、SceneEntities 或 FrameTransforms。</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>This object topic cannot be displayed in a 2D view (type %1). Typically this means the source did not register a parser for the topic, or the type is not yet supported by the built-in viewer.</source>
        <translation>無法在二維檢視中顯示此物件主題（型別為 %1）。通常是因為資料來源未為該主題註冊解析器，或者內建查看器尚不支援此型別。</translation>
    </message>
    <message>
        <location line="+2343"/>
        <location line="+127"/>
        <source>dataset removed</source>
        <translation>資料集已移除</translation>
    </message>
    <message>
        <location line="-2026"/>
        <source>Start Streaming</source>
        <translation>開始接收串流資料</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>The stream could not be started:

%1</source>
        <translation>無法啟動資料串流：

%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Streaming</source>
        <translation>串流資料</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>The stream failed:

%1</source>
        <translation>資料串流發生錯誤：

%1</translation>
    </message>
    <message>
        <location line="+249"/>
        <source>Stop loading…</source>
        <translation>停止載入…</translation>
    </message>
    <message>
        <location line="+56"/>
        <source>Stop loading?</source>
        <translation>停止載入？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>This data is still loading. Keep what has loaded so far, remove all of it, or keep loading?</source>
        <translation>資料仍在載入中。要保留已載入的資料、全部移除，還是繼續載入？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Remove All</source>
        <translation>全部移除</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Stop and Keep</source>
        <translation>停止並保留</translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+1502"/>
        <location line="+117"/>
        <location line="+21"/>
        <location line="+2191"/>
        <location line="+489"/>
        <location line="+2496"/>
        <location line="+1257"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location line="-7997"/>
        <source>Undo</source>
        <translation>復原</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Redo</source>
        <translation>重做</translation>
    </message>
    <message>
        <location line="+95"/>
        <source>No widget selected</source>
        <translation>未選擇檢視元件</translation>
    </message>
    <message>
        <location line="+410"/>
        <source>Loaded test sin/cos data</source>
        <translation>已載入正弦/餘弦測試資料</translation>
    </message>
    <message>
        <location line="+56"/>
        <source>Browser source state is unavailable.</source>
        <translation>瀏覽器資料來源狀態不可用。</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Open a browser data source before saving a source-bound layout.</source>
        <translation>儲存繫結資料來源的版面配置之前，請先在瀏覽器中開啟一個資料來源。</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>Every loaded dataset must be backed by a browser-selected file.</source>
        <translation>每個已載入的資料集都必須來自瀏覽器中選擇的檔案。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>A loaded browser source can no longer be identified.</source>
        <translation>無法再識別某個已載入的瀏覽器資料來源。</translation>
    </message>
    <message>
        <location line="+30"/>
        <source>A browser source no longer has its complete original dataset set.</source>
        <translation>某個瀏覽器資料來源的原始資料集已不完整。</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>A browser source has no usable filename.</source>
        <translation>某個瀏覽器資料來源沒有可用的檔案名稱。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>&apos;%1&apos; has no content fingerprint yet: it is still being computed, or the file changed since it was picked. Save the layout again in a moment, or open the file again.</source>
        <translation>「%1」尚無內容指紋：仍在計算中，或檔案自選取後已變更。請稍後再次儲存版面配置，或重新開啟檔案。</translation>
    </message>
    <message>
        <location line="+105"/>
        <location line="+5580"/>
        <source>The layout still contains an ephemeral browser path and was not downloaded.</source>
        <translation>版面配置仍包含暫時瀏覽器路徑，因此未下載。</translation>
    </message>
    <message>
        <location line="-5444"/>
        <source>Remove all Datasets</source>
        <translation>移除全部資料集</translation>
    </message>
    <message>
        <location line="+180"/>
        <location line="+18"/>
        <source>Marketplace</source>
        <translation>擴充功能市場</translation>
    </message>
    <message>
        <location line="+286"/>
        <source>The source was reloaded, but some workspace bindings could not be mapped to its new datasets.</source>
        <translation>已重新載入資料來源，但部分工作區繫結無法映射到新的資料集。</translation>
    </message>
    <message numerus="yes">
        <location line="+42"/>
        <source>%n derived series</source>
        <translation>
            <numerusform>%n 個衍生序列</numerusform>
        </translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Delete derived series?</source>
        <translation>刪除衍生序列？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>These derived series depend on what you are deleting and will also be removed:

• %1</source>
        <translation>以下衍生序列依賴於將要刪除的內容，也會一並移除：

• %1</translation>
    </message>
    <message>
        <location line="+2"/>
        <location line="+5314"/>
        <source>Delete</source>
        <translation>刪除</translation>
    </message>
    <message>
        <location line="-5203"/>
        <source>Are you sure you want to remove &apos;%1&apos; and its data?</source>
        <translation>確定要移除「%1」及其資料嗎？</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Are you sure you want to remove these %1 datasets and their data?</source>
        <translation>確定要移除這 %1 個資料集及其資料嗎？</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Remove dataset</source>
        <translation>移除資料集</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Remove datasets</source>
        <translation>移除資料集</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Remove</source>
        <translation>移除</translation>
    </message>
    <message>
        <location line="+370"/>
        <source>New release available: &lt;span style=&apos;font-weight:600;&apos;&gt;%1&lt;/span&gt;</source>
        <translation>有新版本可用：&lt;span style=&apos;font-weight:600;&apos;&gt;%1&lt;/span&gt;</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Update with &lt;code&gt;sudo apt update &amp;amp;&amp;amp; sudo apt upgrade&lt;/code&gt;</source>
        <translation>使用以下指令更新：&lt;code&gt;sudo apt update &amp;amp;&amp;amp; sudo apt upgrade&lt;/code&gt;</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Get it, and future releases, through apt:&lt;br&gt;&lt;code&gt;curl -fsSL https://apt.plotjuggler.io/pj4_install.sh | sudo sh&lt;/code&gt;</source>
        <translation>透過 apt 取得目前及後續版本：&lt;br&gt;&lt;code&gt;curl -fsSL https://apt.plotjuggler.io/pj4_install.sh | sudo sh&lt;/code&gt;</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>&lt;a href=&quot;pj-update:maintenance-tool&quot;&gt;Update now&lt;/a&gt; (PlotJuggler will close)</source>
        <translation>&lt;a href=&quot;pj-update:maintenance-tool&quot;&gt;立即更新&lt;/a&gt;（PlotJuggler 將關閉）</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>&lt;a href=&quot;%1&quot;&gt;View on GitHub&lt;/a&gt;</source>
        <translation>&lt;a href=&quot;%1&quot;&gt;在 GitHub 上查看&lt;/a&gt;</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&lt;a href=&quot;%1&quot;&gt;Release notes&lt;/a&gt;</source>
        <translation>&lt;a href=&quot;%1&quot;&gt;版本說明&lt;/a&gt;</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>PlotJuggler is up to date.</source>
        <translation>PlotJuggler 已是最新版本。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Could not check for updates. Please try again later.</source>
        <translation>無法檢查更新，請稍後重試。</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Could not start the PlotJuggler maintenance tool.</source>
        <translation>無法啟動 PlotJuggler 維護工具。</translation>
    </message>
    <message>
        <location line="+168"/>
        <source>Drop the URDF file onto a 3D view.</source>
        <translation>將 URDF 檔案拖到三維檢視上。</translation>
    </message>
    <message>
        <location line="+701"/>
        <source>Nothing to record: start a streaming source first.</source>
        <translation>沒有可錄製的內容：請先啟動一個串流資料來源。</translation>
    </message>
    <message numerus="yes">
        <location line="+1"/>
        <source>Nothing to record: %n active source(s) write decoded samples directly, which cannot be recorded.</source>
        <translation>
            <numerusform>沒有可錄製的內容：%n 個作用中的資料來源直接寫入解碼後的取樣，無法錄製。</numerusform>
        </translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Recording could not start: %1</source>
        <translation>無法開始錄製：%1</translation>
    </message>
    <message numerus="yes">
        <location line="+4"/>
        <source>%n source(s) write decoded samples directly and are not recorded: %1</source>
        <translation>
            <numerusform>%n 個資料來源直接寫入解碼後的取樣，未參與錄製：%1</numerusform>
        </translation>
    </message>
    <message>
        <location line="+10"/>
        <source>0:00 | %1</source>
        <translation>0:00 | %1</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Recording saved to %1</source>
        <translation>錄製已儲存到 %1</translation>
    </message>
    <message numerus="yes">
        <location line="+1"/>
        <source>%n recording(s) saved to %1</source>
        <translation>
            <numerusform>%n 個錄製檔案已儲存到 %1</numerusform>
        </translation>
    </message>
    <message>
        <location line="+9"/>
        <source>%1 (%2)</source>
        <translation>%1（%2）</translation>
    </message>
    <message numerus="yes">
        <location line="+2"/>
        <source>%n of %1 recording(s) had problems: %2</source>
        <translation>
            <numerusform>%1 個錄製檔案中有 %n 個出現問題：%2</numerusform>
        </translation>
    </message>
    <message>
        <location line="+5"/>
        <source> An unfinalized file still opens; run &apos;mcap recover&apos; to rebuild its index.</source>
        <translation> 未正常結束的檔案仍可開啟；執行「mcap recover」可重建索引。</translation>
    </message>
    <message numerus="yes">
        <location line="+5"/>
        <source> (%n message(s) dropped: the disk could not keep up)</source>
        <translation>
            <numerusform>（已丟棄 %n 則訊息：磁碟寫入速度不足）</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+4"/>
        <source> (%n message(s) could not be recorded)</source>
        <translation>
            <numerusform>（%n 則訊息無法錄製）</numerusform>
        </translation>
    </message>
    <message>
        <location line="+7"/>
        <source>%1:%2 | %3</source>
        <translation>%1:%2 | %3</translation>
    </message>
    <message>
        <location line="+6"/>
        <source> | %1 dropped</source>
        <translation> | 已丟棄 %1 條</translation>
    </message>
    <message>
        <location line="+235"/>
        <source>application shutdown</source>
        <translation>應用程式關閉</translation>
    </message>
    <message>
        <location line="+95"/>
        <location line="+494"/>
        <location line="+261"/>
        <location line="+8"/>
        <location line="+41"/>
        <location line="+123"/>
        <location line="+416"/>
        <location line="+8"/>
        <location line="+15"/>
        <location line="+6"/>
        <location line="+437"/>
        <location line="+286"/>
        <location line="+22"/>
        <location line="+393"/>
        <location line="+322"/>
        <source>Load Layout</source>
        <translation>載入版面配置</translation>
    </message>
    <message>
        <location line="-2817"/>
        <location line="+25"/>
        <location line="+3028"/>
        <source>Save Layout</source>
        <translation>儲存版面配置</translation>
    </message>
    <message>
        <location line="-3046"/>
        <source>Requested layout download: %1</source>
        <translation>已要求下載版面配置：%1</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Bind to this data source (stores the stream settings, credentials included)</source>
        <translation>綁定至此資料來源（儲存串流設定，包括認證資訊）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Bind to this data source</source>
        <translation>繫結到此資料來源</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Save Layout with Sources</source>
        <translation>儲存版面配置及資料來源參照</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Requested source-bound layout download: %1</source>
        <translation>已要求下載繫結資料來源的版面配置：%1</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>This browser no longer has that recent layout recipe.</source>
        <translation>此瀏覽器中已沒有該最近使用的版面配置設定。</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Layout file no longer exists: %1</source>
        <translation>版面配置檔案已不存在：%1</translation>
    </message>
    <message>
        <location line="+31"/>
        <source>(no extensions installed)</source>
        <translation>（未安裝擴充功能）</translation>
    </message>
    <message>
        <location line="+117"/>
        <source>(no toolboxes available)</source>
        <translation>（沒有可用的工具箱）</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Cannot open &apos;%1&apos; for reading.</source>
        <translation>無法開啟「%1」進行讀取。</translation>
    </message>
    <message>
        <location line="+1978"/>
        <location line="+507"/>
        <source>A layout still waiting for its data was not loaded: another layout load replaced it.</source>
        <translation>正在等候資料的版面配置未載入：已改為載入另一份版面配置。</translation>
    </message>
    <message>
        <location line="-2425"/>
        <location line="+439"/>
        <source>&apos;%1&apos; cannot be loaded: %2</source>
        <translation>無法載入「%1」：%2</translation>
    </message>
    <message>
        <location line="-4787"/>
        <source>dataset merged</source>
        <translation>資料集已合併</translation>
    </message>
    <message>
        <location line="+389"/>
        <source>Some data received while paused could not be added: %1</source>
        <translation>暫停期間收到的部分資料無法新增。原因為 %1</translation>
    </message>
    <message>
        <location line="+1940"/>
        <source>Remove all datasets</source>
        <translation>移除所有資料集</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Are you sure you want to remove all datasets and their data? Running streams and loads stop. Plots and panels stay, empty, and won&apos;t fill again when the same data returns. This cannot be undone.</source>
        <translation>確定要移除所有資料集及其資料嗎？執行中的串流和載入工作將停止。圖表和面板會保留，但內容將清空。即使再次收到相同的資料，也不會自動填入。此操作無法復原。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Remove all</source>
        <translation>全部移除</translation>
    </message>
    <message>
        <location line="+60"/>
        <source>A layout still waiting for its data was not loaded: all datasets were removed.</source>
        <translation>所有資料集均已移除，仍在等候資料的版面配置未能載入。</translation>
    </message>
    <message>
        <location line="+299"/>
        <source>Update with &lt;code&gt;sudo snap refresh plotjuggler4&lt;/code&gt;</source>
        <translation>使用 &lt;code&gt;sudo snap refresh plotjuggler4&lt;/code&gt; 更新</translation>
    </message>
    <message>
        <location line="+1670"/>
        <location line="+448"/>
        <source>Layout &apos;%1&apos; was saved by a newer PJ4 (pj4_version=%2 &gt; %3); loading best-effort.</source>
        <translation>版面配置「%1」由更高版本的 PJ4 儲存（pj4_version=%2 &gt; %3）；將盡可能載入。</translation>
    </message>
    <message>
        <location line="-432"/>
        <source>Layout &apos;%1&apos; names &apos;%2&apos; relative to its folder, but it has no folder: that data is neither loaded nor bound.</source>
        <translation>版面配置「%1」以相對路徑參照「%2」，但沒有所在資料夾，因此這份資料未載入，也未繫結。</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>same file</source>
        <translation>同一檔案</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>by name</source>
        <translation>依名稱</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>positional</source>
        <translation>依位置</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Layout dataset &quot;%1&quot; %2 %3 (%4)</source>
        <translation>版面配置資料集「%1」：%2 %3（%4）</translation>
    </message>
    <message>
        <location line="+35"/>
        <source>Streaming sources: %1</source>
        <translation>串流資料來源：%1</translation>
    </message>
    <message>
        <location line="+45"/>
        <source>Layout&apos;s data source &apos;%1&apos; does not exist on disk; applying to current data.</source>
        <translation>版面配置的資料來源「%1」在磁碟上不存在；將套用到目前資料。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>does not exist on disk</source>
        <translation>在磁碟上不存在</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>  %1 (streaming)</source>
        <translation>  %1（串流）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>  %1 (streaming, %2)</source>
        <translation>  %1（串流，%2）</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Reload source file</source>
        <translation>重新載入來源檔案</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Reload and start streaming</source>
        <translation>重新載入並啟動串流</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Start streaming</source>
        <translation>啟動串流</translation>
    </message>
    <message numerus="yes">
        <location line="+6"/>
        <source>This layout was saved with %n data source(s):

%1</source>
        <translation>
            <numerusform>此版面配置儲存了 %n 個資料來源的參照：

%1</numerusform>
        </translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Load Layout only</source>
        <translation>僅載入版面配置</translation>
    </message>
    <message>
        <location line="+52"/>
        <source>No data is loaded, and the layout&apos;s data sources could not be restored:

%1</source>
        <translation>目前沒有載入資料，且無法還原版面配置的資料來源：

%1</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Some of the layout&apos;s streaming sources could not be started:

%1</source>
        <translation>版面配置中的部分串流資料來源無法啟動：

%1</translation>
    </message>
    <message>
        <location line="+87"/>
        <source>Layout &apos;%1&apos; fits %2 loaded datasets; it shows the first loaded one, &quot;%3&quot;.</source>
        <translation>版面配置「%1」與 %2 個已載入的資料集相符，將顯示最先載入的「%3」。</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>This layout shows one dataset at a time: %1 cannot be copied for a second dataset.</source>
        <translation>此版面配置一次只顯示一個資料集：無法為第二個資料集複製 %1。</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>The chosen datasets were removed while the question was open; nothing was loaded.</source>
        <translation>詢問期間選取的資料集已移除，未載入任何內容。</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Some of the chosen datasets were removed while the question was open; the layout shows the others.</source>
        <translation>詢問期間部分選取的資料集已移除，版面配置將顯示其餘資料集。</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Stream &apos;%1&apos;: %2</source>
        <translation>串流「%1」：%2</translation>
    </message>
    <message>
        <location line="+87"/>
        <location line="+11"/>
        <location line="+10"/>
        <location line="+64"/>
        <location line="+31"/>
        <location line="+12"/>
        <location line="+134"/>
        <location line="+99"/>
        <location line="+10"/>
        <location line="+7"/>
        <location line="+359"/>
        <location line="+54"/>
        <source>Load source-bound layout</source>
        <translation>載入繫結資料來源的版面配置</translation>
    </message>
    <message>
        <location line="-790"/>
        <source>This layout references cloud-materialized data sources, which are unsupported in the browser. Open it in the desktop PlotJuggler instead.</source>
        <translation>此版面配置參照了從雲端下載的資料來源，瀏覽器暫不支援。請使用桌面版 PlotJuggler 開啟。</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Stream &apos;%1&apos; cannot start: %2</source>
        <translation>串流「%1」無法啟動：%2</translation>
    </message>
    <message>
        <location line="+64"/>
        <source>The layout does not uniquely identify every saved data source.</source>
        <translation>此版面配置無法唯一識別每個已儲存的資料來源。</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>&apos;%1&apos; records a malformed content fingerprint.</source>
        <translation>「%1」記錄的內容指紋格式無效。</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>This layout contains more than one file named &apos;%1&apos;, but no valid content fingerprints to tell them apart safely. Open the sources separately and use a newer source-bound layout.</source>
        <translation>此版面配置包含多個名為「%1」的檔案，但沒有有效的內容指紋可安全區分它們。請分別開啟各資料來源，並使用較新的、與資料來源繫結的版面配置。</translation>
    </message>
    <message>
        <location line="+16"/>
        <location line="+300"/>
        <source>%1 (plugin: %2)</source>
        <translation>%1（外掛程式：%2）</translation>
    </message>
    <message>
        <location line="-294"/>
        <source>This layout was saved with data source &apos;%1&apos;. Reselect that file to reload it, or apply the layout to compatible data already open in this page.</source>
        <translation>此版面配置儲存了資料來源「%1」的參照。請重新選擇該檔案以載入資料，或將版面配置套用到目前頁面中已開啟的相容資料。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>This layout was saved with data source &apos;%1&apos;, whose plugin also reads %2 more file(s) you select next. Reselect that file to reload it, or apply the layout to compatible data already open in this page.</source>
        <translation>此版面配置儲存時使用資料來源「%1」，其外掛還會讀取接下來選取的 %2 個檔案。請重新選取該資料來源檔案以重新載入，或將版面配置套用至此頁面中已開啟的相容資料。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>This layout was saved with %1 data sources. Select source 1 of %1: &apos;%2&apos; for saved slot &apos;%3&apos;. Every file will be staged before any import begins.</source>
        <translation>此版面配置儲存了 %1 個資料來源的參照。請選擇第 1 個資料來源（共 %1 個）：「%2」，對應儲存的槽位「%3」。所有檔案暫存完成後才會開始匯入。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>This layout was saved with %1 data sources, whose plugins also read %4 more file(s) you select after them. Select source 1 of %1: &apos;%2&apos; for saved slot &apos;%3&apos;. Every file will be staged before any import begins.</source>
        <translation>此版面配置儲存時使用了 %1 個資料來源，其外掛還會讀取隨後選取的 %4 個檔案。請選取第 1 個資料來源（共 %1 個）：已儲存槽位「%3」對應的「%2」。所有檔案暫存完成後才會開始匯入。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Reselect source</source>
        <translation>重新選擇資料來源</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Select source 1 of %1</source>
        <translation>選擇資料來源 1 / %1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Apply to current data</source>
        <translation>套用到目前資料</translation>
    </message>
    <message>
        <location line="+102"/>
        <source>The currently open browser data does not uniquely match every saved source.</source>
        <translation>瀏覽器中目前開啟的資料無法與每個已儲存的資料來源一一對應。</translation>
    </message>
    <message>
        <location line="+57"/>
        <source>All files (*)</source>
        <translation>所有檔案 (*)</translation>
    </message>
    <message>
        <location line="+52"/>
        <source>Select &apos;%1&apos; to replay this layout (selected &apos;%2&apos;).</source>
        <translation>請選擇「%1」以重播此版面配置（目前選擇的是「%2」）。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>The selected &apos;%1&apos; is not the file saved as &apos;%2&apos;. Select the original file.</source>
        <translation>所選的「%1」不是儲存時名為「%2」的檔案。請選取原始檔案。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>The selected &apos;%1&apos; is not the file saved for source %2 of %3 (&apos;%4&apos;). Select the original file for that saved slot.</source>
        <translation>選取的「%1」不是第 %2 個資料來源（共 %3 個，「%4」）所儲存的檔案。請選擇該槽位對應的原始檔案。</translation>
    </message>
    <message>
        <location line="+31"/>
        <source>Every data source is staged. Select &apos;%1&apos;, which data source &apos;%2&apos; reads (file %3 of %4). No import has started yet.</source>
        <translation>所有資料來源均已暫存。請選取資料來源「%2」讀取的「%1」（第 %3 個檔案，共 %4 個）。尚未開始匯入。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Select &apos;%1&apos;</source>
        <translation>選取「%1」</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Staged %1 of %2 data sources. Select source %3 of %2: &apos;%4&apos; for saved slot &apos;%5&apos;. No import has started yet.</source>
        <translation>已暫存 %1 個資料來源，共 %2 個。請選擇第 %3 個資料來源（共 %2 個）：「%4」，對應儲存的槽位「%5」。尚未開始匯入。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Select source %1 of %2</source>
        <translation>選擇資料來源 %1 / %2</translation>
    </message>
    <message>
        <location line="+78"/>
        <location line="+465"/>
        <source>&apos;%1&apos; could not be downloaded: %2</source>
        <translation>無法下載「%1」：%2</translation>
    </message>
    <message>
        <location line="-457"/>
        <source>The layout&apos;s data sources exceed the %1 MiB a downloaded layout may load.</source>
        <translation>版面配置的資料來源超過了下載的版面配置可載入的 %1 MiB 限制。</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>&apos;%1&apos; is not the file its layout was saved with (its content fingerprint differs).</source>
        <translation>「%1」不是儲存此版面配置時使用的檔案（內容指紋不同）。</translation>
    </message>
    <message>
        <location line="+82"/>
        <source>A staged source could not be queued for import.</source>
        <translation>某個已暫存的資料來源無法加入匯入佇列。</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>One or more selected sources closed without completing their import.</source>
        <translation>一個或多個選取的資料來源在匯入完成前已關閉。</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Source &apos;%1&apos; produced %2 dataset(s); the layout requires exactly %3.</source>
        <translation>資料來源「%1」產生了 %2 個資料集；此版面配置要求恰好 %3 個。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Source &apos;%1&apos; did not reproduce the saved fan-out dataset order and names.</source>
        <translation>資料來源「%1」未能產生與已儲存的分割資料集相同的順序和名稱。</translation>
    </message>
    <message>
        <location line="+5"/>
        <location line="+30"/>
        <source>The saved Source Timeline contains duplicate track positions.</source>
        <translation>儲存的資料來源時間軸包含重複的軌道位置。</translation>
    </message>
    <message>
        <location line="-16"/>
        <source>A saved Source Timeline offset is outside the supported range.</source>
        <translation>儲存的資料來源時間軸偏移量超出支援範圍。</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>A saved Source Timeline offset is outside the selected dataset&apos;s supported range.</source>
        <translation>儲存的資料來源時間軸偏移量超出所選資料集的支援範圍。</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>The saved Source Timeline contains invalid track positions.</source>
        <translation>儲存的資料來源時間軸包含無效的軌道位置。</translation>
    </message>
    <message>
        <location line="+60"/>
        <source>Stream &apos;%1&apos; could not start: %2</source>
        <translation>串流「%1」未能啟動：%2</translation>
    </message>
    <message>
        <location line="+84"/>
        <source>The failed source replay was removed, but the previous workspace could not be restored exactly.</source>
        <translation>已移除失敗的資料來源重播結果，但無法精確還原之前的工作區。</translation>
    </message>
    <message>
        <location line="+161"/>
        <source>Open Preset</source>
        <translation>開啟預設集</translation>
    </message>
    <message>
        <location line="+233"/>
        <location line="+57"/>
        <source>No data is loaded. Open a data source before applying this layout.</source>
        <translation>目前沒有載入資料。請先開啟資料來源，再套用此版面配置。</translation>
    </message>
    <message>
        <location line="-34"/>
        <source>Layout was parsed but could not be applied to the currently loaded data. Open matching data sources and try again.</source>
        <translation>版面配置已解析，但無法套用到目前載入的資料。請開啟符合的資料來源後重試。</translation>
    </message>
    <message>
        <location line="+22"/>
        <location line="+89"/>
        <source>Loaded layout: %1</source>
        <translation>已載入版面配置：%1</translation>
    </message>
    <message>
        <location line="-43"/>
        <source>Layout was parsed but could not be applied. If a data source was reloaded, it is still loaded.</source>
        <translation>版面配置已解析，但無法套用。若已重新載入資料來源，該資料仍然保留。</translation>
    </message>
    <message>
        <location line="+90"/>
        <source>Layout was parsed but could not be applied.</source>
        <translation>版面配置已解析，但無法套用。</translation>
    </message>
    <message>
        <location line="+191"/>
        <source>%1: %2</source>
        <translation>%1：%2</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>A 2D/3D view</source>
        <translation>二維或三維檢視</translation>
    </message>
    <message numerus="yes">
        <location line="+73"/>
        <source>%n layout reference(s) could not be bound after the import: %1</source>
        <translation>
            <numerusform>匯入後無法繫結 %n 個版面配置參照：%1</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+26"/>
        <source>%n scene layer(s) could not be rebound after progressive load.</source>
        <translation>
            <numerusform>漸進式載入後無法重新繫結 %n 個場景圖層。</numerusform>
        </translation>
    </message>
    <message>
        <location line="+35"/>
        <source>The layout&apos;s derived objects could not be restored: %1 The previous workspace was restored.</source>
        <translation>無法還原版面配置中的衍生物件：%1。已還原先前的工作區。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>The layout&apos;s derived objects could not be restored: %1 The previous workspace could not be fully restored against the reloaded data. The partial layout was kept as the new undo baseline.</source>
        <translation>無法還原版面配置中的衍生物件：%1。重新載入的資料無法完整還原先前的工作區，已將部分還原的版面配置保留為新的復原基準。</translation>
    </message>
    <message>
        <location line="+185"/>
        <source>Layout import was cancelled; the previous workspace was restored.</source>
        <translation>版面配置匯入已取消；已還原之前的工作區。</translation>
    </message>
    <message numerus="yes">
        <location line="+45"/>
        <source>This layout asks to download %n data source(s) from a cloud provider:

%1</source>
        <translation>
            <numerusform>此版面配置要求從雲端提供者下載 %n 個資料來源：

%1</numerusform>
        </translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Trust and import</source>
        <translation>信任並匯入</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Skip these sources</source>
        <translation>跳過這些資料來源</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Cancel layout load</source>
        <translation>取消載入版面配置</translation>
    </message>
    <message numerus="yes">
        <location line="+190"/>
        <source>%n derived series saved in the layout restored once their input arrived.</source>
        <translation>
            <numerusform>輸入資料到達後，已還原版面配置中儲存的 %n 條衍生序列。</numerusform>
        </translation>
    </message>
    <message>
        <location line="+91"/>
        <source>The layout&apos;s streaming sources cannot be saved: %1</source>
        <translation>無法儲存版面配置中的串流資料來源：%1</translation>
    </message>
    <message>
        <location line="+30"/>
        <source>Cannot open &apos;%1&apos; for writing.</source>
        <translation>無法開啟「%1」進行寫入。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Failed to write layout to &apos;%1&apos;: %2</source>
        <translation>無法將版面配置寫入「%1」：%2</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Failed to finalize layout &apos;%1&apos;: %2</source>
        <translation>無法完成版面配置「%1」的儲存：%2</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Saved layout: %1</source>
        <translation>已儲存版面配置：%1</translation>
    </message>
    <message>
        <location line="+1871"/>
        <source>Legend position: left-click walks TR → TL → BL → BR, then unchecks at TR before the next cycle. Right-click toggles show/hide at the current corner.</source>
        <translation>圖例位置：左鍵依次切換右上 → 左上 → 左下 → 右下，然後在右上角關閉顯示，再開始下一輪。右鍵切換目前角落圖例的顯示或隱藏。</translation>
    </message>
    <message>
        <location line="-2011"/>
        <location line="+230"/>
        <source>A derived series saved in the layout could not be restored and was skipped.</source>
        <translation>版面配置中儲存的一個衍生序列無法還原，已略過。</translation>
    </message>
    <message>
        <location line="+134"/>
        <source>&apos;%1&apos; has no owner and cannot be deleted from here</source>
        <translation>「%1」沒有擁有者，無法在此刪除</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&apos;%1&apos; was created by %2 and cannot be deleted from here</source>
        <translation>「%1」由 %2 建立，無法在此刪除</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>&apos;%1&apos; cannot be deleted: &apos;%2&apos; of %3 reads its output</source>
        <translation>無法刪除「%1」：%3 的「%2」正在讀取其輸出</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>&apos;%1&apos; cannot be deleted: the protected &apos;%2&apos; reads its output</source>
        <translation>無法刪除「%1」：受保護的「%2」正在讀取其輸出</translation>
    </message>
    <message>
        <location line="+85"/>
        <source>Delete derived topic?</source>
        <translation>刪除衍生主題？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>These derived topics read what you are deleting. They stay, but report a missing input:

• %1</source>
        <translation>以下衍生主題讀取您將要刪除的內容。它們會保留，但會回報缺少輸入：

• %1</translation>
    </message>
    <message>
        <location line="+452"/>
        <location line="+57"/>
        <source>The saved per-source time offsets could not be applied.</source>
        <translation>無法套用已儲存的各資料來源時間偏移。</translation>
    </message>
    <message numerus="yes">
        <location line="-40"/>
        <source>%n curve(s) have no matching data: %1</source>
        <translation>
            <numerusform>%n 條曲線沒有符合的資料：%1</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+27"/>
        <source>%n layout curve(s) could not be bound: %1</source>
        <translation>
            <numerusform>%n 條版面配置曲線無法繫結：%1</numerusform>
        </translation>
    </message>
    <message>
        <location line="+25"/>
        <source>A 2D/3D scene could not restore its layers (the element is named in the log).</source>
        <translation>某個二維/三維場景無法還原圖層（記錄檔中已標明對應元素）。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Scene layers have no matching data: %1</source>
        <translation>場景圖層沒有符合的資料：%1</translation>
    </message>
    <message numerus="yes">
        <location line="+6"/>
        <source>%n scene layer(s) could not be rebound and were omitted.</source>
        <translation>
            <numerusform>%n 個場景圖層無法重新繫結，已省略。</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+8"/>
        <source>%n scene layer(s) are not yet bound.</source>
        <translation>
            <numerusform>%n 個場景圖層尚未繫結。</numerusform>
        </translation>
    </message>
    <message>
        <location line="+115"/>
        <source>Unable to restore undo state</source>
        <translation>無法還原復原狀態</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Unable to restore redo state</source>
        <translation>無法還原重做狀態</translation>
    </message>
    <message numerus="yes">
        <location line="+570"/>
        <source>The layout references %n curve(s) not present in the current data:</source>
        <translation>
            <numerusform>此版面配置參照了目前資料中不存在的 %n 條曲線：</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+7"/>
        <source>  … and %n more
</source>
        <translation>
            <numerusform>  …以及另外 %n 條
</numerusform>
        </translation>
    </message>
    <message>
        <location line="+7"/>
        <source>These derived objects of the layout cannot be restored over the current data and are skipped:</source>
        <translation>無法依目前資料還原版面配置中的下列衍生物件，已略過：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>The layout&apos;s data sources could not be restored:</source>
        <translation>無法還原此版面配置的資料來源：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Choose how to handle them:</source>
        <translation>請選擇處理方式：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Missing curves</source>
        <translation>缺失的曲線</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Missing layout data</source>
        <translation>版面配置缺少資料</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Remove from plots</source>
        <translation>從圖表中移除</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Continue without them</source>
        <translation>略過並繼續</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>No &lt;root&gt; element at the top of the layout.</source>
        <translation>版面配置頂層缺少 &lt;root&gt; 元素。</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>No &lt;tabbed_widget&gt; element in the layout.</source>
        <translation>版面配置中缺少 &lt;tabbed_widget&gt; 元素。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>The plot tabs could not be reconstructed from the layout.</source>
        <translation>無法從版面配置重建圖表分頁。</translation>
    </message>
    <message>
        <location line="+214"/>
        <source>Link X axis</source>
        <translation>聯動 X 軸</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Zoom Out All</source>
        <translation>縮放至全部資料</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Show/Hide the grid</source>
        <translation>顯示或隱藏網格</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Cycle TimeTracker display: line only / line + value / line + value + name</source>
        <translation>切換時間游標顯示：僅游標線 / 游標線和數值 / 游標線、數值和名稱</translation>
    </message>
    <message>
        <location line="+30"/>
        <source>Show point in plot</source>
        <translation>顯示游標處資料點的數值</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Keep aspect ratio of XY plots (1:1)</source>
        <translation>保持 XY 圖表的縱橫比為 1:1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Show data point markers on curves</source>
        <translation>顯示曲線上的資料點標記</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Drop a blue reference line at the playback position; values render as delta from there</source>
        <translation>在播放位置新增藍色參考線；數值顯示為相對於該位置的差值</translation>
    </message>
    <message>
        <location line="+113"/>
        <source>Align sources: line every source&apos;s start up at the earliest start</source>
        <translation>對齊資料來源：將各資料來源的起點對齊到最早的起點</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Align sources: line every source&apos;s end up at the latest end</source>
        <translation>對齊資料來源：將各資料來源的終點對齊到最晚的終點</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Zoom out to fit all sources</source>
        <translation>縮放以顯示全部資料來源</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Snap to neighbouring dataset edges while dragging</source>
        <translation>拖曳時吸附到相鄰資料集的邊界</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Reset all timeline changes</source>
        <translation>重設時間軸的全部變更</translation>
    </message>
    <message>
        <location line="+283"/>
        <source>Cancel download?</source>
        <translation>取消下載？</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>A download is in progress. Cancel it and close?</source>
        <translation>下載正在進行中。是否取消下載並關閉？</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Cancel download &amp;&amp; close</source>
        <translation>取消下載並關閉</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Keep downloading</source>
        <translation>繼續下載</translation>
    </message>
    <message>
        <location line="+215"/>
        <source>Failed to publish toolbox services for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈工具箱服務：%2</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Failed to publish data-processor services for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈資料處理器服務：%2</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Failed to publish the source-promotion service for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈資料來源轉換服務：%2</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Failed to publish the playback service for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈播放服務：%2</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Failed to publish the viewport service for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈檢視區域服務：%2</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Failed to publish the plot-tab service for &apos;%1&apos;: %2</source>
        <translation>無法為「%1」發佈圖表分頁服務：%2</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>An AI agent is controlling PlotJuggler through MCP. Click to see what it is running and stop it; closing this page stops it too.</source>
        <translation>AI 代理程式正在透過 MCP 控制 PlotJuggler。按一下可查看並停止其任務；關閉此頁面也會停止任務。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>An AI agent is controlling PlotJuggler through MCP. Click to see what it is running and stop it. Turn this off in Preferences → Appearance.</source>
        <translation>AI 代理程式正在透過 MCP 控制 PlotJuggler。按一下可查看並停止其任務。可在「偏好設定 → 外觀」中關閉此功能。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>AI agents</source>
        <translation>AI 代理程式</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>AI agent: %1</source>
        <translation>AI 代理程式：%1</translation>
    </message>
    <message numerus="yes">
        <location line="+2"/>
        <source>%1 · %n running</source>
        <translation>
            <numerusform>%1 · %n 個任務正在執行</numerusform>
        </translation>
    </message>
    <message>
        <location line="+46"/>
        <source>The MCP server could not listen on 127.0.0.1, so AI agents cannot reach PlotJuggler.</source>
        <translation>MCP 伺服器無法監聽 127.0.0.1，因此 AI 代理程式無法連線至 PlotJuggler。</translation>
    </message>
    <message>
        <location line="+35"/>
        <source>Not connecting to the AI agent relay %1: it must be an http address on this computer (127.0.0.1).</source>
        <translation>未連線至 AI 代理程式中繼 %1：它必須是本機（127.0.0.1）的 http 位址。</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Toolbox</source>
        <translation>工具箱</translation>
    </message>
    <message>
        <location line="+54"/>
        <source>Toolbox &apos;%1&apos; not found in catalog</source>
        <translation>目錄中未找到工具箱「%1」</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Failed to bind toolbox &apos;%1&apos;: %2</source>
        <translation>無法繫結工具箱「%1」：%2</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Toolbox &apos;%1&apos; returned no dialog</source>
        <translation>工具箱「%1」未傳回對話方塊</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Failed to build the panel UI for &apos;%1&apos;</source>
        <translation>無法建立「%1」的面板介面</translation>
    </message>
    <message>
        <location line="+178"/>
        <source>Layout restore kept the current pinned panels: &apos;%1&apos; has a job still running.</source>
        <translation>還原版面配置時保留了目前固定的面板：「%1」仍有工作在執行。</translation>
    </message>
</context>
<context>
    <name>PJ::MarkerTimeline</name>
    <message>
        <location filename="../../pj_widgets/src/MarkerTimeline.cpp" line="+357"/>
        <source>Delete marker</source>
        <translation>刪除標記</translation>
    </message>
</context>
<context>
    <name>PJ::MarketplaceDiagnostics</name>
    <message>
        <location filename="../../pj_marketplace/src/core/RegistryManager.cpp" line="+99"/>
        <source>Registry parse error: missing or empty required string field &quot;%1&quot;</source>
        <translation>擴充功能清單解析錯誤：缺少必需的字串欄位「%1」，或該欄位為空</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Registry parse error: field &quot;%1&quot; must be a string</source>
        <translation>擴充功能清單解析錯誤：欄位「%1」必須是字串</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>JSON parse error: %1</source>
        <translation>JSON 解析錯誤：%1</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Registry JSON root must be an object</source>
        <translation>擴充功能清單 JSON 根節點必須是物件</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Registry JSON missing &quot;extensions&quot; array</source>
        <translation>擴充功能清單 JSON 缺少「extensions」陣列</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Each entry in &quot;extensions&quot; must be a JSON object</source>
        <translation>「extensions」中的每個條目都必須是 JSON 物件</translation>
    </message>
    <message>
        <location line="+69"/>
        <source>Registry resolution error: %1</source>
        <translation>擴充套件清單比對錯誤：%1</translation>
    </message>
</context>
<context>
    <name>PJ::MarketplaceWindow</name>
    <message>
        <location filename="../../pj_marketplace/include/pj_marketplace/marketplace_window.hpp" line="+147"/>
        <location filename="../../pj_marketplace/src/ui/marketplace_window.cpp" line="+787"/>
        <source>Installing</source>
        <translation>正在安裝</translation>
    </message>
    <message>
        <location filename="../../pj_marketplace/src/ui/marketplace_window.cpp" line="-555"/>
        <source>PlotJuggler Marketplace</source>
        <translation>PlotJuggler 擴充功能市場</translation>
    </message>
    <message>
        <location line="+46"/>
        <source>Name</source>
        <translation>名稱</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Category</source>
        <translation>分類</translation>
    </message>
    <message>
        <location line="+0"/>
        <location line="+525"/>
        <source>Installed</source>
        <translation>已安裝</translation>
    </message>
    <message>
        <location line="-525"/>
        <source>Marketplace</source>
        <translation>擴充功能市場</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Description</source>
        <translation>說明</translation>
    </message>
    <message>
        <location line="+78"/>
        <source>&quot;%1&quot; is already installed at version %2, the same version the archive carries.

Replace it? The replacement is applied the next time PlotJuggler starts.</source>
        <translation>「%1」已安裝版本 %2，與壓縮檔中的版本相同。

是否取代？取代將在下次啟動 PlotJuggler 時生效。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>&quot;%1&quot; is already installed at version %2. The archive carries version %3.

Replace it? The replacement is applied the next time PlotJuggler starts.</source>
        <translation>「%1」已安裝版本 %2，壓縮檔中的版本為 %3。

是否取代？取代將在下次啟動 PlotJuggler 時生效。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Replace installed extension?</source>
        <translation>取代已安裝的擴充功能？</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Replace</source>
        <translation>取代</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Loading registry...</source>
        <translation>正在載入擴充功能清單…</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Failed to load registry</source>
        <translation>載入擴充功能清單失敗</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Ready — %1 extensions loaded</source>
        <translation>就緒：已載入 %1 個擴充功能</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Extension %1 staged — will be active after restart</source>
        <translation>擴充功能 %1 已暫存，將在重新啟動後生效</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>%1 is already installed — the archive is identical, nothing changed</source>
        <translation>%1 已安裝；壓縮檔內容完全相同，未作變更</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>%1 v%2 is already installed — the archive is identical, nothing changed</source>
        <translation>%1 v%2 已安裝；壓縮檔內容完全相同，未作變更</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Extension %1 staged — will be uninstalled after restart</source>
        <translation>擴充功能 %1 的解除安裝已暫存，將在重新啟動後完成</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Extension %1 will revert to its bundled version after restart</source>
        <translation>擴充功能 %1 將在重新啟動後還原為內建版本</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Registry error: %1</source>
        <translation>擴充功能清單錯誤：%1</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Verifying</source>
        <translation>正在驗證</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Extracting</source>
        <translation>正在解壓</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Installation failed: %1</source>
        <translation>安裝失敗：%1</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Uninstalled %1</source>
        <translation>已解除安裝 %1</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Uninstall failed: %1</source>
        <translation>解除安裝失敗：%1</translation>
    </message>
    <message>
        <location line="+10"/>
        <location line="+524"/>
        <source>Marketplace diagnostic: %1</source>
        <translation>擴充功能市場診斷：%1</translation>
    </message>
    <message>
        <location line="-463"/>
        <source>Update available: v%1</source>
        <translation>有可用更新：v%1</translation>
    </message>
    <message>
        <location line="+113"/>
        <source>⚠ Update to v%1 available, but blocked — %2</source>
        <translation>⚠ 可更新至 v%1，但更新被阻止：%2</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>⚠ Incompatible — %1</source>
        <translation>⚠ 不相容：%1</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>requires PJ %1+</source>
        <translation>需要 PJ %1 或更高版本</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>installed: v%1</source>
        <translation>已安裝：v%1</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Changelog</source>
        <translation>更新記錄</translation>
    </message>
    <message>
        <location line="+32"/>
        <source>Uninstalling</source>
        <translation>正在解除安裝</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Downgrading</source>
        <translation>正在降級</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Needs Restart</source>
        <translation>需要重新啟動</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Update</source>
        <translation>更新</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Local newer</source>
        <translation>本機版本較新</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Install</source>
        <translation>安裝</translation>
    </message>
    <message>
        <location line="+21"/>
        <location line="+13"/>
        <source>Uninstall</source>
        <translation>解除安裝</translation>
    </message>
    <message>
        <location line="-10"/>
        <source>This extension ships with the application and cannot be uninstalled</source>
        <translation>此擴充功能隨應用程式提供，無法解除安裝</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Downgrade to bundled v%1</source>
        <translation>降級到內建版本 v%1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Reverts to the bundled version v%1 on the next launch</source>
        <translation>下次啟動時還原為內建版本 v%1</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Visit Website</source>
        <translation>前往網站</translation>
    </message>
    <message>
        <location line="+130"/>
        <source>%1 of %2 extensions shown</source>
        <translation>已顯示 %1 個擴充功能，共 %2 個</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>  ·  %1 queued</source>
        <translation>  ·  %1 項排隊中</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>  ·  %1 failed</source>
        <translation>  ·  %1 項失敗</translation>
    </message>
    <message>
        <location line="+55"/>
        <source>Details (%1)</source>
        <translation>詳細資料（%1）</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Details</source>
        <translation>詳細資料</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Install plugin from local ZIP</source>
        <translation>從本機 ZIP 安裝外掛程式</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Plugin package (*.zip)</source>
        <translation>外掛程式套件 (*.zip)</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Installed %1 from file</source>
        <translation>已從檔案安裝 %1</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Installed %1 v%2 from file</source>
        <translation>已從檔案安裝 %1 v%2</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Installed %1 v%2</source>
        <translation>已安裝 %1 v%2</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Installed %1</source>
        <translation>已安裝 %1</translation>
    </message>
    <message>
        <location line="+63"/>
        <source>Installed version is newer than registry version</source>
        <translation>已安裝的版本高於擴充功能清單中的版本</translation>
    </message>
    <message>
        <location line="+42"/>
        <source>Marketplace Diagnostics</source>
        <translation>擴充功能市場診斷資訊</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>ERROR</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>INFO</source>
        <translation>資訊</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>No diagnostics.</source>
        <translation>沒有診斷資訊。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>An extension change is staged. Restart PlotJuggler to apply it.</source>
        <translation>有一項擴充功能變更等待套用。請重新啟動 PlotJuggler 使其生效。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>%1 extension changes are staged. Restart PlotJuggler to apply them.</source>
        <translation>有 %1 項擴充功能變更等待套用。請重新啟動 PlotJuggler 使其生效。</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Restart required</source>
        <translation>需要重新啟動</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>

Details: %1</source>
        <translation>

詳細資料：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Could not load marketplace registry</source>
        <translation>無法載入擴充功能清單</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>The marketplace registry could not be loaded. Only the extensions already installed on this machine are shown; new extensions and updates are unavailable until it loads correctly.</source>
        <translation>無法載入擴充功能清單。目前僅顯示本機已安裝的擴充功能；擴充功能清單成功載入之前，無法取得新擴充功能或更新。</translation>
    </message>
    <message>
        <location line="-836"/>
        <source>Finished with 1 failure — see Diagnostics for details.</source>
        <translation>已完成，其中 1 項失敗。詳細資料請查看診斷資訊。</translation>
    </message>
    <message>
        <location line="-97"/>
        <source>Extension %1 will be enabled when the Marketplace closes</source>
        <translation>關閉擴充功能市場後將啟用擴充功能 %1</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Extension %1 will be disabled when the Marketplace closes</source>
        <translation>關閉擴充功能市場後將停用擴充功能 %1</translation>
    </message>
    <message>
        <location line="+97"/>
        <source>Finished with %1 failures — see Diagnostics for details.</source>
        <translation>已完成，其中 %1 項失敗。詳細資料請查看診斷資訊。</translation>
    </message>
</context>
<context>
    <name>PJ::McpJobsDialog</name>
    <message>
        <location filename="../src/ui/McpJobsDialog.cpp" line="+23"/>
        <source>AI agent activity</source>
        <translation>AI 代理程式活動</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Stop</source>
        <translation>停止</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>%1 · %2 · %3 s
%4</source>
        <translation>%1 · %2 · %3 秒
%4</translation>
    </message>
</context>
<context>
    <name>PJ::McpServer</name>
    <message>
        <location filename="../src/mcp/McpServer.cpp" line="+526"/>
        <source>an MCP client</source>
        <translation>一個 MCP 用戶端</translation>
    </message>
    <message>
        <location line="+113"/>
        <source>AI agent (%1)</source>
        <translation>AI 代理程式（%1）</translation>
    </message>
    <message>
        <location filename="../src/mcp/McpServerTools.cpp" line="+243"/>
        <source>An AI agent asked you to choose: </source>
        <translation>AI 代理程式要求選擇：</translation>
    </message>
    <message>
        <location line="+1221"/>
        <source>Load Layout</source>
        <translation>載入版面配置</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>An AI agent wants to load a layout. It replaces your tabs, plots, scenes and derived series.</source>
        <translation>AI 代理程式要求載入版面配置，這將取代目前的分頁、圖表、場景與衍生序列。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Replace</source>
        <translation>取代</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
</context>
<context>
    <name>PJ::MediaViewerWidget</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/media_viewer_widget.cpp" line="+51"/>
        <source>GPU rendering is unavailable: Qt could not create a QRhi for this window.</source>
        <translation>無法使用 GPU 算繪：Qt 無法為此視窗建立 QRhi。</translation>
    </message>
    <message>
        <location line="+893"/>
        <source>GPU rendering is unavailable (%1): the render target could not be created.</source>
        <translation>無法使用 GPU 算繪（%1）：無法建立算繪目標。</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>GPU rendering is unavailable (%1): the image pipeline could not be created.</source>
        <translation>無法使用 GPU 算繪（%1）：無法建立影像管線。</translation>
    </message>
</context>
<context>
    <name>PJ::MessageBox</name>
    <message>
        <location filename="../../pj_custom_widgets/widget/src/CustomWidgetDockWidget.cpp" line="+2"/>
        <location filename="../../pj_plotting/widget/src/PlotWidget.cpp" line="+600"/>
        <location filename="../../pj_widgets/src/MessageBox.cpp" line="+306"/>
        <location line="+6"/>
        <source>OK</source>
        <translation>確定</translation>
    </message>
    <message>
        <location filename="../../pj_widgets/src/MessageBox.cpp" line="-176"/>
        <source>Don&apos;t show again.</source>
        <translation>不再顯示。</translation>
    </message>
</context>
<context>
    <name>PJ::PixelInspector</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/pixel_inspector.cpp" line="+308"/>
        <location line="+85"/>
        <location line="+28"/>
        <source>Position: %1, %2</source>
        <translation>位置：%1，%2</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Depth: %1 m</source>
        <translation>深度：%1 m</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Depth: — (no data)</source>
        <translation>深度：—（無資料）</translation>
    </message>
</context>
<context>
    <name>PJ::PlotConfigPanel</name>
    <message>
        <location filename="../src/ui/PlotConfigPanel.cpp" line="+34"/>
        <source>Line width 1.0</source>
        <translation>線寬 1.0</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Line width 1.5</source>
        <translation>線寬 1.5</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Line width 2.0</source>
        <translation>線寬 2.0</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Line width 3.0</source>
        <translation>線寬 3.0</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Lines</source>
        <translation>線條</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Dots</source>
        <translation>散點</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Lines and Dots</source>
        <translation>線條和散點</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Sticks</source>
        <translation>棒狀</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Steps (pre)</source>
        <translation>階梯（前置）</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Steps (post)</source>
        <translation>階梯（後置）</translation>
    </message>
</context>
<context>
    <name>PJ::PlotDocker</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotDocker.cpp" line="+631"/>
        <source>Plugin unavailable</source>
        <translation>外掛程式不可用</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Plugin unavailable: %1</source>
        <translation>外掛程式不可用：%1</translation>
    </message>
</context>
<context>
    <name>PJ::PlotRhiCanvas</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotRhiCanvas.cpp" line="+572"/>
        <source>text atlas %1x%2 exceeds backend texture limit %3</source>
        <translation>文字圖集大小 %1x%2 超出算繪後端的貼圖上限 %3</translation>
    </message>
    <message>
        <location line="+395"/>
        <source>GPU plot renderer unavailable</source>
        <translation>GPU 圖表算繪器不可用</translation>
    </message>
</context>
<context>
    <name>PJ::PlotStatsPanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotStatsPanel.cpp" line="+91"/>
        <source>Series Name</source>
        <translation>序列名稱</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Samples Count</source>
        <translation>樣本數</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Minimum</source>
        <translation>最小值</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Maximum</source>
        <translation>最大值</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Peak to Peak</source>
        <translation>峰對峰值</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Average</source>
        <translation>平均值</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>RMS</source>
        <translation>均方根</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Std Dev</source>
        <translation>標準差</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Mean Abs Value</source>
        <translation>絕對值的平均值</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Avg Interval</source>
        <translation>平均取樣間隔</translation>
    </message>
    <message>
        <location line="+95"/>
        <source>%1 (hidden)</source>
        <translation>%1（已隱藏）</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>no data</source>
        <translation>無資料</translation>
    </message>
</context>
<context>
    <name>PJ::PlotWidget</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotWidget.cpp" line="-209"/>
        <source>Statistics</source>
        <translation>統計資訊</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Statistics | %1</source>
        <translation>統計資訊 ｜ %1</translation>
    </message>
    <message>
        <location line="+121"/>
        <source>%1 vs %2</source>
        <translation>%1 vs %2</translation>
    </message>
    <message>
        <location line="+36"/>
        <location line="+50"/>
        <source>Duplicate name</source>
        <translation>名稱重複</translation>
    </message>
    <message>
        <location line="-50"/>
        <location line="+51"/>
        <source>A curve named &quot;%1&quot; already exists in this plot.</source>
        <translation>此圖表中已存在名為「%1」的曲線。</translation>
    </message>
    <message>
        <location line="+58"/>
        <source>computing %1%</source>
        <translation>正在計算 %1%</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>not computed</source>
        <translation>尚未計算</translation>
    </message>
    <message>
        <location line="+965"/>
        <source>dataset %1</source>
        <translation>資料集 %1</translation>
    </message>
    <message>
        <location line="+103"/>
        <source>Computing markers…</source>
        <translation>正在計算標記…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Marker rule failed</source>
        <translation>標記規則執行失敗</translation>
    </message>
    <message>
        <location line="+252"/>
        <source>Timeseries curves can not be dropped on an XY plot.</source>
        <translation>不能將時間序列曲線拖放到 XY 圖中。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Create XY plots by dropping two curves on an empty plot.</source>
        <translation>將兩條曲線拖放到空白圖表中，即可建立 XY 圖。</translation>
    </message>
    <message>
        <location line="+55"/>
        <source>Split &amp;Horizontally</source>
        <translation>水平分割(&amp;H)</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Split &amp;Vertically</source>
        <translation>垂直分割(&amp;V)</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>&amp;Remove ALL curves</source>
        <translation>移除全部曲線(&amp;R)</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>&amp;Zoom Out</source>
        <translation>縮小至全範圍(&amp;Z)</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Zoom Out Horizontally</source>
        <translation>水平縮放至完整範圍</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Zoom Out Vertically</source>
        <translation>垂直縮放至可見資料範圍</translation>
    </message>
    <message>
        <location line="+173"/>
        <source>Apply Filter...</source>
        <translation>套用濾波器…</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Show Data Statistics...</source>
        <translation>顯示資料統計資訊…</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Copy</source>
        <translation>複製</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Paste</source>
        <translation>貼上</translation>
    </message>
</context>
<context>
    <name>PJ::PlotYRangePanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotYRangePanel.cpp" line="+49"/>
        <source>Default limits</source>
        <translation>還原預設範圍</translation>
    </message>
</context>
<context>
    <name>PJ::PreferencesDialog</name>
    <message>
        <location filename="../src/PreferencesDialog.cpp" line="+132"/>
        <source>Preferences</source>
        <translation>偏好設定</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Appearance</source>
        <translation>外觀</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Plotting</source>
        <translation>繪圖</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Scene 2D</source>
        <translation>二維場景</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Scene 3D</source>
        <translation>三維場景</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Plugins</source>
        <translation>外掛程式</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Recording</source>
        <translation>錄製</translation>
    </message>
    <message>
        <location line="+69"/>
        <source>global</source>
        <translation>全域</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>per plot</source>
        <translation>每個圖表</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>memes</source>
        <translation>趣圖</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>serious</source>
        <translation>簡潔識別</translation>
    </message>
    <message>
        <location line="+4"/>
        <location line="+2"/>
        <source>%1 (Experimental)</source>
        <translation>%1（實驗性）</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Chinese translations are experimental (plugins stay in English). Language changes take effect after reloading the page.</source>
        <translation>中文翻譯為實驗性功能（外掛程式仍為英文）。語言變更將在重新載入頁面後生效。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Automatic</source>
        <translation>自動</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Manual</source>
        <translation>手動</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>local</source>
        <translation>本機</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>UTC</source>
        <translation>UTC</translation>
    </message>
    <message>
        <location line="+82"/>
        <source>This folder does not exist.</source>
        <translation>此資料夾不存在。</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Remove the selected folder</source>
        <translation>移除選取的資料夾</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Add a plugin folder…</source>
        <translation>新增外掛程式資料夾…</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Add plugin folder</source>
        <translation>新增外掛程式資料夾</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>default</source>
        <translation>預設</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>custom</source>
        <translation>自訂</translation>
    </message>
    <message>
        <location line="+29"/>
        <source>Add a folder…</source>
        <translation>加入資料夾…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Add a folder with robot packages</source>
        <translation>加入包含機器人套件的資料夾</translation>
    </message>
    <message>
        <location line="+9"/>
        <location line="+49"/>
        <source>Leave empty to use the default folder: %1</source>
        <translation>留空以使用預設資料夾：%1</translation>
    </message>
    <message>
        <location line="-43"/>
        <source>Choose the recordings folder…</source>
        <translation>選擇錄製資料夾…</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Choose the recordings folder</source>
        <translation>選擇錄製資料夾</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Open the recordings folder</source>
        <translation>開啟錄製資料夾</translation>
    </message>
    <message>
        <location line="+36"/>
        <source>Choose the source cache folder…</source>
        <translation>選擇資料來源快取資料夾…</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Choose the source cache folder</source>
        <translation>選擇資料來源快取資料夾</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Open the source cache folder</source>
        <translation>開啟資料來源快取資料夾</translation>
    </message>
</context>
<context>
    <name>PJ::PresetController</name>
    <message>
        <location filename="../src/PresetController.cpp" line="+66"/>
        <source>could not write %1: %2</source>
        <translation>無法寫入 %1：%2</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>This page link names more than one preset (%1).</source>
        <translation>此頁面連結指定了多個預設集（%1）。</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Preset &apos;%1&apos; cannot be opened: this page&apos;s preset list is invalid.</source>
        <translation>無法開啟預設集「%1」：此頁面的預設集清單無效。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>This page has no preset named &apos;%1&apos;.</source>
        <translation>此頁面沒有名為「%1」的預設集。</translation>
    </message>
</context>
<context>
    <name>PJ::RangeCalendarWidget</name>
    <message>
        <location filename="../../pj_widgets/src/DateRangePicker.cpp" line="-332"/>
        <source>January</source>
        <translation>一月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>February</source>
        <translation>二月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>March</source>
        <translation>三月</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>April</source>
        <translation>四月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>May</source>
        <translation>五月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>June</source>
        <translation>六月</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>July</source>
        <translation>七月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>August</source>
        <translation>八月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>September</source>
        <translation>九月</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>October</source>
        <translation>十月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>November</source>
        <translation>十一月</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>December</source>
        <translation>十二月</translation>
    </message>
</context>
<context>
    <name>PJ::RecentFilesMenu</name>
    <message>
        <location filename="../../pj_widgets/src/RecentFilesMenu.cpp" line="+21"/>
        <source>Clear Recent</source>
        <translation>清除最近記錄</translation>
    </message>
</context>
<context>
    <name>PJ::Scene2DConfigPanel</name>
    <message>
        <location filename="../src/ui/Scene2DConfigPanel.cpp" line="+53"/>
        <source>Layers</source>
        <translation>圖層</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Rotation</source>
        <translation>旋轉</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Rotate every layer clockwise</source>
        <translation>順時針旋轉所有圖層</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Settings</source>
        <translation>設定</translation>
    </message>
</context>
<context>
    <name>PJ::Scene2DDockWidget</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/Scene2DDockWidget.cpp" line="+316"/>
        <location line="+165"/>
        <source>2D View</source>
        <translation>二維檢視</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>2D View - %1</source>
        <translation>二維檢視 - %1</translation>
    </message>
</context>
<context>
    <name>PJ::Scene2DLayer</name>
    <message>
        <location filename="../../pj_scene2D/widgets/src/layers/scene2d_layer.cpp" line="+47"/>
        <source>No active session</source>
        <translation>沒有作用中的工作階段</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Layer source could not be created</source>
        <translation>無法建立圖層資料來源</translation>
    </message>
</context>
<context>
    <name>PJ::Scene3DConfigPanel</name>
    <message>
        <location filename="../src/ui/Scene3DConfigPanel.cpp" line="+258"/>
        <source>Topics</source>
        <translation>主題</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Settings</source>
        <translation>設定</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Copy parameters</source>
        <translation>複製參數</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Paste parameters</source>
        <translation>貼上參數</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Apply these parameters to all topics of the same type</source>
        <translation>將這些參數套用到所有同型別的主題</translation>
    </message>
    <message>
        <location line="+106"/>
        <source>Camera</source>
        <translation>相機</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Make the camera follow a TF frame&apos;s position</source>
        <translation>使相機跟隨 TF 座標系的位置</translation>
    </message>
    <message>
        <location line="+1"/>
        <location line="+663"/>
        <source>None</source>
        <translation>無</translation>
    </message>
    <message>
        <location line="-654"/>
        <source>Recenter the camera on the followed frame</source>
        <translation>將相機重新對準所跟隨的座標系</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Follow frame</source>
        <translation>跟隨座標系</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Grid</source>
        <translation>網格</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>Line grid</source>
        <translation>線框網格</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Checkerboard</source>
        <translation>棋盤格</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Show/hide the grid</source>
        <translation>顯示或隱藏網格</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Style:</source>
        <translation>樣式：</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Size (m)</source>
        <translation>大小（公尺）</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Divisions</source>
        <translation>分格數</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Transforms and RobotModel</source>
        <translation>座標轉換與機器人模型</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Show/hide lines connecting each TF frame to its parent</source>
        <translation>顯示或隱藏各 TF 座標系與其父座標系之間的連線</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Frames size (m)</source>
        <translation>座標系大小（公尺）</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Show/hide the TF frames</source>
        <translation>顯示或隱藏 TF 座標系</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Frames opacity</source>
        <translation>座標系不透明度</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Topic</source>
        <translation>主題</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>URL</source>
        <translation>URL</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Add a robot model from the selected source</source>
        <translation>從所選來源新增機器人模型</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Model/URDF</source>
        <translation>模型/URDF</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Show/hide visual meshes</source>
        <translation>顯示或隱藏外觀網格</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Meshes opacity</source>
        <translation>網格不透明度</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Show/hide collision meshes</source>
        <translation>顯示或隱藏碰撞網格</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Collision opacity</source>
        <translation>碰撞網格不透明度</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>TF frame whose motion trail to draw</source>
        <translation>要繪製運動軌跡的 TF 座標系</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Add a motion trail for the selected frame</source>
        <translation>新增所選座標系的運動軌跡</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Create Trail</source>
        <translation>建立軌跡</translation>
    </message>
    <message>
        <location line="+170"/>
        <location line="+18"/>
        <source>URDF files (*.urdf *.xml);;All files (*)</source>
        <translation>URDF 檔案 (*.urdf *.xml);;所有檔案 (*)</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Load URDF</source>
        <translation>載入 URDF</translation>
    </message>
    <message>
        <location line="+19"/>
        <location line="+2"/>
        <source>Load robot model</source>
        <translation>載入機器人模型</translation>
    </message>
    <message>
        <location line="-2"/>
        <location line="+2"/>
        <source>No robot description topic in this dataset.</source>
        <translation>此資料集中沒有機器人描述主題。</translation>
    </message>
    <message>
        <location line="+106"/>
        <source>Remove this robot model</source>
        <translation>移除此機器人模型</translation>
    </message>
</context>
<context>
    <name>PJ::Scene3DDockWidget</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/Scene3DDockWidget.cpp" line="+371"/>
        <location line="+369"/>
        <location line="+272"/>
        <location line="+1226"/>
        <location line="+3"/>
        <source>3D View</source>
        <translation>三維檢視</translation>
    </message>
    <message>
        <location line="-1757"/>
        <source>Fixed frame</source>
        <translation>固定座標系</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Camera model</source>
        <translation>相機模型</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Orbit</source>
        <translation>環繞</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>XYOrbit</source>
        <translation>XY 平面環繞</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Fly</source>
        <translation>飛行</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Top-down ortho</source>
        <translation>俯視正交</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Reset view to default</source>
        <translation>將檢視重設為預設狀態</translation>
    </message>
    <message>
        <location line="+229"/>
        <location line="+272"/>
        <location line="+1229"/>
        <source>3D View - %1</source>
        <translation>三維檢視 - %1</translation>
    </message>
    <message>
        <location line="-1489"/>
        <location line="+19"/>
        <source>Robot model</source>
        <translation>機器人模型</translation>
    </message>
    <message>
        <location line="+183"/>
        <source>Create trail for &apos;%1&apos;</source>
        <translation>建立「%1」的軌跡</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Set as fixed frame</source>
        <translation>設為固定座標系</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Follow this frame</source>
        <translation>跟隨此座標系</translation>
    </message>
    <message>
        <location line="+701"/>
        <source>Frame &apos;%1&apos; can&apos;t be resolved</source>
        <translation>無法解析座標系「%1」</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Frame &apos;%1&apos; is not connected to fixed frame &apos;%2&apos;</source>
        <translation>座標系「%1」未連接至固定座標系「%2」</translation>
    </message>
    <message>
        <location line="+63"/>
        <source>a 3D view does not show object_type=&quot;%1&quot;</source>
        <translation>三維檢視無法顯示 object_type=&quot;%1&quot;</translation>
    </message>
    <message>
        <location line="+42"/>
        <source>Only depth-encoded images can be displayed in a 3D view. Use a 2D view for colour images.</source>
        <translation>三維檢視只能顯示深度編碼影像。彩色影像請使用 二維檢視。</translation>
    </message>
</context>
<context>
    <name>PJ::SceneDockWidget</name>
    <message>
        <location filename="../../pj_scene_common/src/scene_dock_widget.cpp" line="+149"/>
        <source>computing (%1)</source>
        <translation>正在計算（%1）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>computing…</source>
        <translation>正在計算…</translation>
    </message>
    <message>
        <location line="+203"/>
        <source>this view cannot show it</source>
        <translation>目前的檢視無法顯示此物件</translation>
    </message>
    <message>
        <location line="+562"/>
        <source>&lt;%1&gt; &quot;%2&quot; was skipped: %3</source>
        <translation>已略過 &lt;%1&gt;「%2」：%3</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>it could not be restored</source>
        <translation>無法還原此物件</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>the layout names this topic twice</source>
        <translation>版面配置中重複引用了此主題</translation>
    </message>
    <message>
        <location line="+46"/>
        <source>This view shows dataset %1; a topic from dataset %2 cannot be added to it.</source>
        <translation>此檢視顯示資料集 %1；無法在其中新增資料集 %2 的主題。</translation>
    </message>
    <message>
        <location line="+11"/>
        <location line="+9"/>
        <source>#%1</source>
        <translation>#%1</translation>
    </message>
</context>
<context>
    <name>PJ::Search</name>
    <message>
        <location filename="../../pj_widgets/src/Search.cpp" line="+49"/>
        <source>Filter...</source>
        <translation>篩選…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Filter</source>
        <translation>篩選</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Clear filter</source>
        <translation>清除篩選</translation>
    </message>
</context>
<context>
    <name>PJ::SourcePromotionHost</name>
    <message>
        <location filename="../src/SourcePromotionHost.cpp" line="+62"/>
        <source>the committed load did not preserve dataset %1</source>
        <translation>已提交的載入未保留資料集 %1</translation>
    </message>
    <message>
        <location line="+39"/>
        <source>promoted</source>
        <translation>已轉為檔案資料來源</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>the replacement load was cancelled</source>
        <translation>取代載入已取消</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>the load committed without attaching the source record</source>
        <translation>載入已提交，但未附帶資料來源記錄</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>the replacement load failed</source>
        <translation>取代載入失敗</translation>
    </message>
    <message>
        <location line="+121"/>
        <source>dataset %1 was not produced by this plugin&apos;s ingest</source>
        <translation>資料集 %1 並非由此外掛程式匯入產生</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>the file loader was destroyed</source>
        <translation>檔案載入器已銷毀</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>the file loader rejected the request</source>
        <translation>檔案載入器拒絕了要求</translation>
    </message>
</context>
<context>
    <name>PJ::StreamingSourceManager</name>
    <message>
        <location filename="../src/StreamingSourceManager.cpp" line="+308"/>
        <source>No stream source selected.</source>
        <translation>未選擇串流資料來源。</translation>
    </message>
    <message>
        <location line="+91"/>
        <source>Plugin &apos;%1&apos;: createHandle failed.</source>
        <translation>外掛程式「%1」：createHandle 失敗。</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Could not create the time domain.</source>
        <translation>無法建立時間域。</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>createDataset failed: %1</source>
        <translation>createDataset 失敗：%1</translation>
    </message>
    <message>
        <location line="+54"/>
        <source>Plugin &apos;%1&apos;: %2</source>
        <translation>外掛程式「%1」：%2</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Stream plugin &apos;%1&apos; not found.</source>
        <translation>未找到串流資料外掛程式「%1」。</translation>
    </message>
    <message>
        <location line="+67"/>
        <source>Plugin contract violation: %1. Reinstall the plugin from the Marketplace.</source>
        <translation>外掛程式介面契約違規：%1。請從擴充功能市場重新安裝此外掛程式。</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Plugin &apos;%1&apos;: loadConfig (post-dialog) failed: %2</source>
        <translation>外掛程式「%1」：對話方塊關閉後 loadConfig 失敗：%2</translation>
    </message>
    <message>
        <location line="+60"/>
        <source>Stream plugin &apos;%1&apos; is not installed.</source>
        <translation>尚未安裝串流外掛程式「%1」。</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Plugin &apos;%1&apos; refused the saved configuration: %2</source>
        <translation>外掛程式「%1」拒絕了已儲存的組態：%2</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Plugin &apos;%1&apos;: start failed: %2</source>
        <translation>外掛程式「%1」：啟動失敗：%2</translation>
    </message>
</context>
<context>
    <name>PJ::TabbedPlotWidget</name>
    <message>
        <location filename="../../pj_plotting/widget/src/TabbedPlotWidget.cpp" line="+94"/>
        <source>Tab name</source>
        <translation>分頁名稱</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Close tab</source>
        <translation>關閉分頁</translation>
    </message>
    <message>
        <location line="+192"/>
        <source>Add tab</source>
        <translation>新增分頁</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>Toggle left panel</source>
        <translation>顯示或隱藏左側面板</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Toggle bottom panel</source>
        <translation>顯示或隱藏底部面板</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Toggle right panel</source>
        <translation>顯示或隱藏右側面板</translation>
    </message>
    <message>
        <location line="+202"/>
        <source>%1 (copy)</source>
        <translation>%1（副本）</translation>
    </message>
    <message>
        <location line="+199"/>
        <source>Duplicate tab</source>
        <translation>複製分頁</translation>
    </message>
</context>
<context>
    <name>PJ::TailFollowOverlay</name>
    <message>
        <location filename="../../pj_widgets/src/TailFollowOverlay.cpp" line="+20"/>
        <source>Jump to the latest</source>
        <translation>跳到最新位置</translation>
    </message>
</context>
<context>
    <name>PJ::TimePickerWidget</name>
    <message>
        <location filename="../../pj_widgets/src/DateRangePicker.cpp" line="-90"/>
        <source>From time:</source>
        <translation>開始時間：</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>To time:</source>
        <translation>結束時間：</translation>
    </message>
</context>
<context>
    <name>PJ::Timeline</name>
    <message>
        <location filename="../../pj_widgets/src/Timeline.cpp" line="+574"/>
        <source>Align</source>
        <translation>對齊</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Shift every source so their starts line up at the earliest start</source>
        <translation>平移各資料來源，將它們的起點對齊到最早的起點</translation>
    </message>
    <message>
        <location line="+94"/>
        <source>Streaming: pause playback to interact with the timeline</source>
        <translation>正在接收串流資料：暫停播放後可操作時間軸</translation>
    </message>
</context>
<context>
    <name>PJ::TitleBar</name>
    <message>
        <location filename="../src/TitleBar.cpp" line="+38"/>
        <source>&amp;File</source>
        <translation>檔案(&amp;F)</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&amp;Toolbox</source>
        <translation>工具箱(&amp;T)</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&amp;Help</source>
        <translation>說明(&amp;H)</translation>
    </message>
    <message numerus="yes">
        <location line="+85"/>
        <source>%n extension update(s) available</source>
        <translation>
            <numerusform>%n 個擴充功能有可用更新</numerusform>
        </translation>
    </message>
    <message>
        <location line="+71"/>
        <source>Restore</source>
        <translation>還原</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Maximize</source>
        <translation>最大化</translation>
    </message>
    <message>
        <location line="+56"/>
        <source>New errors</source>
        <translation>新的錯誤</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Diagnostics</source>
        <translation>診斷資訊</translation>
    </message>
</context>
<context>
    <name>PJ::VisualizationPlaceholderWidget</name>
    <message>
        <location filename="../../pj_widgets/src/VisualizationPlaceholderWidget.cpp" line="+248"/>
        <source>Split &amp;Horizontally</source>
        <translation>水平分割(&amp;H)</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Split &amp;Vertically</source>
        <translation>垂直分割(&amp;V)</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>&amp;Paste</source>
        <translation>貼上(&amp;P)</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Plot</source>
        <translation>繪圖</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>2D</source>
        <translation>二維</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>3D</source>
        <translation>三維</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Log</source>
        <translation>日誌</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>State Transitions</source>
        <translation>狀態變化</translation>
    </message>
    <message>
        <location line="+3"/>
        <location line="+42"/>
        <source>Custom Widget</source>
        <translation>自訂控制項</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>No custom widgets installed.</source>
        <translation>未安裝自訂控制項。</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>No custom widgets installed. Get them from the Marketplace.</source>
        <translation>未安裝自訂控制項。請從擴充功能市場取得。</translation>
    </message>
</context>
<context>
    <name>PJ::WelcomePresetsDialog</name>
    <message>
        <location filename="../src/WelcomePresetsDialog.cpp" line="+42"/>
        <source>Welcome to PlotJuggler</source>
        <translation>歡迎使用 PlotJuggler</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>Loading %1…</source>
        <translation>正在載入 %1…</translation>
    </message>
    <message>
        <location line="+32"/>
        <source>%1 could not be loaded: another layout is still loading.</source>
        <translation>無法載入 %1：另一個版面配置仍在載入中。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>%1 could not be loaded.</source>
        <translation>無法載入 %1。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Opening %1…</source>
        <translation>正在開啟 %1…</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Downloading %1: %2 of %3 MB</source>
        <translation>正在下載 %1：%2 / %3 MB</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Downloading %1: %2 MB</source>
        <translation>正在下載 %1：%2 MB</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>No preview</source>
        <translation>沒有預覽</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Open</source>
        <translation>開啟</translation>
    </message>
</context>
<context>
    <name>PJ::XYCurveDialog</name>
    <message>
        <location filename="../../pj_plotting/widget/src/XYCurveDialog.cpp" line="+19"/>
        <source>New XY Curve</source>
        <translation>新增 XY 曲線</translation>
    </message>
</context>
<context>
    <name>PJ::log_view::LogTableModel</name>
    <message>
        <location filename="../../pj_log/widget/src/LogTableModel.cpp" line="+140"/>
        <source>Time</source>
        <translation>時間</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Level</source>
        <translation>層級</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Source</source>
        <translation>來源</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Category</source>
        <translation>類別</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Topic</source>
        <translation>主題</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Message</source>
        <translation>訊息</translation>
    </message>
</context>
<context>
    <name>PlotConfigPanel</name>
    <message>
        <location filename="../src/ui/PlotConfigPanel.ui" line="+14"/>
        <source>Curve Width</source>
        <translation>曲線寬度</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Curve Style</source>
        <translation>曲線樣式</translation>
    </message>
</context>
<context>
    <name>PlotStatsPanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotStatsPanel.ui" line="+35"/>
        <source>Calculate statistics from:</source>
        <translation>統計範圍：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Visible range</source>
        <translation>可見範圍</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Whole series</source>
        <translation>整個序列</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>PlotYRangePanel</name>
    <message>
        <location filename="../../pj_plotting/widget/src/PlotYRangePanel.ui" line="+13"/>
        <source>Y Range</source>
        <translation>Y 軸範圍</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Max:</source>
        <translation>最大值：</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Fix the top of the Y axis; unchecked, it follows the data</source>
        <translation>固定 Y 軸上限。取消勾選後，上限會隨資料自動調整</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Y axis maximum</source>
        <translation>Y 軸最大值</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Min:</source>
        <translation>最小值：</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Fix the bottom of the Y axis; unchecked, it follows the data</source>
        <translation>固定 Y 軸下限。取消勾選後，下限會隨資料自動調整</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Y axis minimum</source>
        <translation>Y 軸最小值</translation>
    </message>
</context>
<context>
    <name>PreferencesContent</name>
    <message>
        <location filename="../src/PreferencesDialog.ui" line="+180"/>
        <source>Language:</source>
        <translation>語言：</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>Chinese translations are experimental (plugins stay in English). Language changes take effect after restarting PlotJuggler.</source>
        <translation>中文翻譯為實驗性功能（外掛程式仍為英文）。語言變更將在重新啟動 PlotJuggler 後生效。</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Theme:</source>
        <translation>佈景主題：</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Icon size:</source>
        <translation>圖示大小：</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Icon padding:</source>
        <translation>圖示邊距：</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Layout padding:</source>
        <translation>版面配置邊距：</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Layout spacing:</source>
        <translation>版面配置間距：</translation>
    </message>
    <message>
        <location line="+38"/>
        <source>Float precision:</source>
        <translation>浮點數精度：</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Remove the system window frame and draw PlotJuggler&apos;s own title bar instead. Takes effect the next time PlotJuggler starts.</source>
        <translation>移除系統視窗邊框，改用 PlotJuggler 自繪標題列。下次啟動 PlotJuggler 時生效。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Frameless window (needs restart):</source>
        <translation>無邊框視窗（需重新啟動）：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Render plots on a GPU-accelerated canvas (faster); off uses the software raster canvas. Applies to newly created plots; existing plots keep their current canvas.</source>
        <translation>使用 GPU 加速畫布繪製圖表（速度更快）；關閉後使用軟體點陣畫布。僅適用於新增圖表，現有圖表保留目前的畫布。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>GPU canvas:</source>
        <translation>GPU 畫布：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>What to show on startup: a random meme, or a clean branded banner.</source>
        <translation>啟動時顯示的內容：隨機趣味圖片，或簡潔的品牌橫幅。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Splashscreen:</source>
        <translation>啟動畫面：</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>On startup, quietly check GitHub for a newer PlotJuggler release and show a notification if one is available.</source>
        <translation>啟動時在背景檢查 GitHub 上是否有 PlotJuggler 新版本，並在有更新時顯示通知。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Check for updates on startup:</source>
        <translation>啟動時檢查更新：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>On startup, send one anonymous ping to count daily users: a hashed machine id, OS name and version, CPU architecture, app version, and package type. Never any personal data, file names, paths, or usage behavior.</source>
        <translation>啟動時傳送一次匿名要求，以統計每日使用者數。內容包括經雜湊處理的機器識別碼、作業系統名稱與版本、CPU 架構、應用程式版本，以及套件類型。不包含任何個人資料、檔案名稱、路徑或使用行為。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Anonymous usage statistics (&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler/blob/main/docs/TELEMETRY.md#what-is-sent&quot;&gt;what is sent&lt;/a&gt;):</source>
        <translation>匿名使用統計（&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler/blob/main/docs/TELEMETRY.md#what-is-sent&quot;&gt;傳送內容&lt;/a&gt;）：</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Anonymous usage statistics</source>
        <translation>匿名使用統計</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Once a day, send anonymous counters of which features and plugins were used: how often a plugin opened a file, streamed, decoded or created a panel, and which plugins are installed. Plugins that are not public are never named. Never any personal data, file names, paths, or topic names.</source>
        <translation>每天傳送一次匿名功能及外掛使用計數：外掛開啟檔案、接收串流、解碼或建立面板的次數，以及已安裝的外掛。非公開外掛不會上傳名稱。不會傳送個人資訊、檔案名稱、路徑或主題名稱。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Anonymous feature usage (&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler/blob/main/docs/TELEMETRY.md#daily-usage-report&quot;&gt;what is sent&lt;/a&gt;):</source>
        <translation>匿名功能使用情況（&lt;a href=&quot;https://github.com/PlotJuggler/PlotJuggler/blob/main/docs/TELEMETRY.md#daily-usage-report&quot;&gt;傳送內容&lt;/a&gt;）：</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Anonymous feature usage</source>
        <translation>匿名功能使用統計</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Open and save files with the system&apos;s own file dialog instead of PlotJuggler&apos;s (Save Layout keeps PlotJuggler&apos;s). It does not stall on disconnected network drives, but does not follow the app&apos;s theme.</source>
        <translation>使用系統內建的檔案對話方塊開啟和儲存檔案，而非 PlotJuggler 的對話方塊（儲存版面配置仍使用 PlotJuggler 的對話方塊）。它不會因已中斷連線的網路磁碟機而停滯，但不會套用應用程式的佈景主題。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>System file dialog:</source>
        <translation>系統檔案對話方塊：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Serve the Model Context Protocol on this computer only (127.0.0.1, behind a secret token), so AI agents such as Claude Code or Codex can open files, read series, and draw in their own tabs. The status bar names an agent while it is active. Shows whether outside agents may connect now (also when allowed with --mcp); on by default; applies on OK. An agent a toolbox plugin starts itself gets its own private access and does not need this.</source>
        <translation>僅在本機提供模型內容協定服務（127.0.0.1，由秘密權杖保護），讓 Claude Code 或 Codex 等 AI 代理程式能開啟檔案、讀取序列並在各自的分頁中繪圖。代理程式活動時，狀態列會顯示其名稱。此項顯示目前是否允許外部代理程式連線（包括透過 --mcp 允許時）；預設開啟，按一下「確定」後生效。工具箱外掛程式自行啟動的代理程式具有獨立的專用存取權限，無需開啟此項。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Let AI agents control PlotJuggler (MCP server):</source>
        <translation>允許 AI 代理程式控制 PlotJuggler（MCP 伺服器）：</translation>
    </message>
    <message>
        <location line="+23"/>
        <location line="+16"/>
        <source>Memory that the images, point clouds and other objects of all live streams may use together. Past it, the oldest are dropped first, even inside the streaming buffer length. While streaming is paused, the data that keeps arriving may use as much again. Applies at once to running streams.</source>
        <translation>所有即時串流的影像、點雲等物件共用此記憶體上限。超出上限時，即使仍在緩衝時間內，也會先捨棄最早的物件。暫停串流時，持續傳入的資料最多可額外占用同樣大小的記憶體。變更立即套用至執行中的串流。</translation>
    </message>
    <message>
        <location line="-13"/>
        <source>Streaming memory for images and clouds (MiB):</source>
        <translation>影像與點雲的串流記憶體上限（MiB）：</translation>
    </message>
    <message>
        <location line="+59"/>
        <source>Rescale a plot&apos;s vertical axis to fit its curves whenever a curve is added or removed (the shared time axis is left unchanged).</source>
        <translation>新增或移除曲線時，自動調整圖表縱軸以適合曲線範圍（共用時間軸保持不變）。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Auto-zoom plots:</source>
        <translation>自動縮放圖表：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Curves color sequence:</source>
        <translation>曲線配色順序：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Automatic re-runs a changed marker rule on its own, at the reload rate below. Manual only flags it as needing a refresh, reachable from the dataset&apos;s &quot;Refresh derived&quot; action.</source>
        <translation>自動模式會依下方的重新載入頻率自動重新執行已變更的標記規則。手動模式僅會標記為需要重新整理，可從資料集的「重新整理衍生標記」操作觸發。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Derived markers:</source>
        <translation>衍生標記：</translation>
    </message>
    <message>
        <location line="+20"/>
        <location line="+16"/>
        <source>How often Automatic mode is allowed to re-run a changed marker rule.</source>
        <translation>自動模式重新執行已變更標記規則的最高頻率。</translation>
    </message>
    <message>
        <location line="-13"/>
        <source>Reload rate:</source>
        <translation>重新載入頻率：</translation>
    </message>
    <message>
        <location line="+22"/>
        <source> Hz</source>
        <translation> Hz</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Time zone of the clock times shown while the date-time toggle (bottom left) is on.</source>
        <translation>開啟左下角的日期時間開關時，時鐘時間顯示所使用的時區。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Clock time zone:</source>
        <translation>時鐘時區：</translation>
    </message>
    <message>
        <location line="+46"/>
        <source>Coming soon</source>
        <translation>即將推出</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Between two transform samples, move frames smoothly instead of holding the earlier pose until the next one.</source>
        <translation>在兩個轉換取樣點之間平滑移動座標系，而不是維持前一個位姿直到下一個取樣點。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Interpolate transforms between samples:</source>
        <translation>在取樣點之間對轉換進行內插：</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Folders searched for robot packages (package://):</source>
        <translation>搜尋機器人套件的資料夾（package://）：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Add robot package folder</source>
        <translation>新增機器人套件資料夾</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Remove robot package folder</source>
        <translation>移除機器人套件資料夾</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Add your ROS workspace or any folder that holds robot packages: packages are found in its subfolders. The folders in $ROS_PACKAGE_PATH and $AMENT_PREFIX_PATH, and /opt/ros/&lt;distro&gt;/share, are searched too.</source>
        <translation>加入 ROS 工作區或任一包含機器人套件的資料夾：程式會在其子資料夾中尋找套件，也會搜尋 $ROS_PACKAGE_PATH、$AMENT_PREFIX_PATH 指定的資料夾及 /opt/ros/&lt;distro&gt;/share。</translation>
    </message>
    <message>
        <location line="+32"/>
        <source>Local folders with custom plugins:</source>
        <translation>自訂外掛程式的本機資料夾：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Add plugin folder</source>
        <translation>新增外掛程式資料夾</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Remove plugin folder</source>
        <translation>移除外掛程式資料夾</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>List of default folders (in order of precedence):</source>
        <translation>預設資料夾清單（按優先順序排列）：</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Marketplace registry URL:</source>
        <translation>擴充功能清單 URL：</translation>
    </message>
    <message>
        <location line="+32"/>
        <source>Custom registry URL</source>
        <translation>自訂擴充套件清單 URL</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>Every Record press creates one folder here holding one standard MCAP file per recorded source. Recordings capture the raw messages of the topics each stream is subscribed to; sources that write decoded samples directly (no message format) are not recorded.</source>
        <translation>每次點選錄製都會在此建立一個資料夾，為每個參與錄製的資料來源儲存一個標準 MCAP 檔案。錄製內容為各資料串流已訂閱主題的原始訊息；直接寫入解碼後取樣的資料來源（無訊息格式）不會參與錄製。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Recordings folder:</source>
        <translation>錄製資料夾：</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>default: app data folder / recordings</source>
        <translation>預設：應用程式資料資料夾 / recordings</translation>
    </message>
    <message>
        <location line="+21"/>
        <location line="+16"/>
        <source>Memory EACH recorded source may hold in flight. Once a source fills it, that source drops its largest queued messages rather than holding on to them. Recording several sources can hold this much for each of them.</source>
        <translation>每個錄製資料來源允許占用的待寫入記憶體。某個資料來源用滿配額後，會丟棄其佇列中最大的訊息。錄製多個資料來源時，每個資料來源均可分別占用此額度。</translation>
    </message>
    <message>
        <location line="-13"/>
        <source>Write queue per source (MiB):</source>
        <translation>每個資料來源的寫入佇列（MiB）：</translation>
    </message>
    <message>
        <location line="+29"/>
        <source>One MCAP file per recorded source, per Record press. Recording never slows a stream down. Hover a setting for details.</source>
        <translation>每次錄製為每個資料來源儲存一個 MCAP 檔案。錄製不會降低資料串流速度。將滑鼠懸停在設定上可查看詳細資料。</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Local copies of cloud downloads, so a saved layout can restore them instantly and offline. Disposable: a missing entry is simply re-downloaded. A new folder takes effect the next time PlotJuggler starts.</source>
        <translation>儲存雲端下載的本機副本，讓已儲存的版面配置能夠快速離線還原。快取可隨時清理，缺失的條目會重新下載。新的資料夾設定將在下次啟動 PlotJuggler 時生效。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Source cache folder:</source>
        <translation>資料來源快取資料夾：</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>default: app data folder / source_cache</source>
        <translation>預設：應用程式資料資料夾 / source_cache</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Disk space the source cache may occupy. Oldest artifacts are removed first when the budget is exceeded; artifacts a loaded dataset still reads are never removed. A new budget takes effect the next time PlotJuggler starts.</source>
        <translation>資料來源快取可占用的磁碟空間。超出配額時優先移除最舊的檔案；已載入資料集仍在讀取的檔案不會被移除。新的配額將在下次啟動 PlotJuggler 時生效。</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Source cache budget (GB):</source>
        <translation>資料來源快取配額（GB）：</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Disk space the source cache may occupy. Oldest artifacts are removed first when the budget is exceeded; artifacts a loaded dataset still reads are never removed.</source>
        <translation>資料來源快取可占用的磁碟空間。超出配額時優先移除最舊的檔案；已載入資料集仍在讀取的檔案不會被移除。</translation>
    </message>
    <message>
        <location line="+19"/>
        <location line="+16"/>
        <source>When on, each cloud download is also saved into the source cache so a saved layout can restore it offline. Applies immediately; turning it off never removes existing cached copies, and they keep restoring.</source>
        <translation>啟用後，每次雲端下載都會同時寫入資料來源快取，以便已儲存的版面配置離線還原。立即生效；關閉此選項不會移除已有快取，已有快取仍可用於還原。</translation>
    </message>
    <message>
        <location line="-13"/>
        <source>Capture downloads for offline restore:</source>
        <translation>快取下載以供離線還原：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Cloud downloads are cached locally so saved layouts restore offline. Folder and budget apply at the next start.</source>
        <translation>雲端下載會快取在本機，供已儲存的版面配置離線還原。資料夾和配額變更將在下次啟動時生效。</translation>
    </message>
    <message>
        <location line="+68"/>
        <source>Reset to defaults</source>
        <translation>還原預設設定</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>OK</source>
        <translation>確定</translation>
    </message>
</context>
<context>
    <name>PresetCatalog</name>
    <message>
        <location filename="../../pj_runtime/src/PresetCatalog.cpp" line="+62"/>
        <source>preset index is not valid JSON: %1</source>
        <translation>預設集索引不是有效的 JSON：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>preset index has no &quot;presets&quot; array</source>
        <translation>預設集索引沒有「presets」陣列</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>preset #%1 is not an object</source>
        <translation>第 %1 個預設集不是物件</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>preset #%1 has a field that is not a string</source>
        <translation>第 %1 個預設集包含非字串欄位</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>preset #%1 has no id</source>
        <translation>第 %1 個預設集沒有 ID</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>duplicate preset id &quot;%1&quot;</source>
        <translation>預設集 ID「%1」重複</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>preset &quot;%1&quot; has no usable http(s) layout</source>
        <translation>預設集「%1」沒有可用的 http(s) 版面配置</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>preset &quot;%1&quot; has no usable http(s) thumbnail</source>
        <translation>預設集「%1」沒有可用的 http(s) 縮圖</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>preset &quot;%1&quot; has a &quot;listed&quot; that is not true or false</source>
        <translation>預設集「%1」的 &quot;listed&quot; 欄位必須是 true 或 false</translation>
    </message>
</context>
<context>
    <name>QAbstractFileIconProvider</name>
    <message>
        <location filename="../src/AppLanguage.cpp" line="+80"/>
        <source>Drive</source>
        <translation>磁碟機</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Unknown</source>
        <translation>未知</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>File Folder</source>
        <comment>Match Windows Explorer</comment>
        <translation>資料夾</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Folder</source>
        <comment>All other platforms</comment>
        <translation>資料夾</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Alias</source>
        <comment>macOS Finder</comment>
        <translation>替身</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Shortcut</source>
        <comment>All other platforms</comment>
        <translation>捷徑</translation>
    </message>
</context>
<context>
    <name>QFileDialog</name>
    <message>
        <location line="-13"/>
        <source>&amp;Look in:</source>
        <translation>尋找範圍(&amp;L)：</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Files of &amp;type:</source>
        <translation>檔案類型(&amp;T)：</translation>
    </message>
</context>
<context>
    <name>QObject</name>
    <message>
        <location filename="../src/BrowserPersistence.cpp" line="+740"/>
        <source>The layout is not a bounded, source-free browser recipe.</source>
        <translation>此版面配置不符合瀏覽器版面配置設定的要求：大小受限且不包含資料來源。</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Browser storage rejected the recent layout recipe; it remains available for this page only.</source>
        <translation>瀏覽器儲存未能儲存此最近使用的版面配置設定；它僅在目前頁面中可用。</translation>
    </message>
    <message>
        <location filename="../src/BundledAdsTranslationKeys.h" line="+8"/>
        <source>List All Tabs</source>
        <translation>列出所有分頁</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Detach Group</source>
        <translation>分離分組</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Minimize</source>
        <translation>最小化</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close Tab</source>
        <translation>關閉分頁</translation>
    </message>
    <message>
        <location filename="../src/DialogPresenter.cpp" line="+71"/>
        <source>File selection failed</source>
        <translation>檔案選擇失敗</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>selected file</source>
        <translation>所選檔案</translation>
    </message>
    <message>
        <location line="+2"/>
        <location filename="../src/FileLoader.cpp" line="-1923"/>
        <location line="+87"/>
        <location line="+7"/>
        <location filename="../src/MainWindow.cpp" line="-10823"/>
        <source>OK</source>
        <translation>確定</translation>
    </message>
    <message>
        <location filename="../src/FileLoader.cpp" line="-93"/>
        <location line="+88"/>
        <source>Yes</source>
        <translation>是</translation>
    </message>
    <message>
        <location line="-87"/>
        <location line="+88"/>
        <source>No</source>
        <translation>否</translation>
    </message>
    <message>
        <location line="-87"/>
        <location line="+88"/>
        <source>Continue</source>
        <translation>繼續</translation>
    </message>
    <message>
        <location line="-87"/>
        <location line="+88"/>
        <source>Abort</source>
        <translation>中止</translation>
    </message>
    <message>
        <location line="-87"/>
        <location line="+83"/>
        <location filename="../tests/wasm_acceptance_probes.inc" line="+185"/>
        <location line="+303"/>
        <location line="+1136"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../tests/wasm_acceptance_probes.inc" line="-1574"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+132"/>
        <source>Reselect source</source>
        <translation>重新選擇資料來源</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Select source </source>
        <translation>選擇資料來源 </translation>
    </message>
    <message>
        <location line="+299"/>
        <source>Stop loading?</source>
        <translation>停止載入？</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Remove All</source>
        <translation>全部移除</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Stop and Keep</source>
        <translation>停止並保留</translation>
    </message>
    <message>
        <location line="+387"/>
        <source>Toggle right panel</source>
        <translation>顯示或隱藏右側面板</translation>
    </message>
    <message>
        <location filename="../src/ToolboxPresenter.cpp" line="+246"/>
        <source>Move to a tab</source>
        <translation>移至分頁</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Move to docked panel</source>
        <translation>移至停駐面板</translation>
    </message>
    <message>
        <location filename="../src/ui/AboutDialog.cpp" line="-30"/>
        <source>Third-party licences</source>
        <translation>第三方授權條款</translation>
    </message>
    <message>
        <location filename="../src/ui/CurveListPanel.cpp" line="-1091"/>
        <source>Camera calibration topic, used automatically by 2D and 3D views. It cannot be displayed on its own, but a plugin panel can read it.</source>
        <translation>相機校正主題，由 二維與三維 檢視自動使用。無法單獨顯示，但外掛程式面板可以讀取。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Incremental map update, applied automatically to its occupancy grid. It cannot be displayed on its own, but a Custom Widget panel can read it.</source>
        <translation>增量地圖更新會自動套用至其佔據網格。它無法單獨顯示，但自訂控制項面板可以讀取它。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Incremental mesh map update, applied automatically to its mesh map. It cannot be displayed on its own, but a Custom Widget panel can read it.</source>
        <translation>增量網格地圖更新會自動套用至其網格地圖。它無法單獨顯示，但自訂控制項面板可以讀取它。</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Drop it on a Custom Widget panel.</source>
        <translation>將其拖放至自訂控制項面板。</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>No view can display this topic type.</source>
        <translation>沒有檢視能夠顯示此主題型別。</translation>
    </message>
    <message>
        <location filename="../src/ui/Scene3DConfigPanel.cpp" line="-768"/>
        <location line="+62"/>
        <source>Robot description topic</source>
        <translation>機器人描述主題</translation>
    </message>
    <message>
        <location line="-48"/>
        <location line="+65"/>
        <source>Load URDF from URL</source>
        <translation>從 URL 載入 URDF</translation>
    </message>
    <message>
        <location filename="../../pj_dialog_host/src/dialog_engine.cpp" line="+452"/>
        <location filename="../../pj_dialog_host/src/panel_engine.cpp" line="+473"/>
        <source>Select File</source>
        <translation>選擇檔案</translation>
    </message>
    <message>
        <location line="+56"/>
        <location filename="../../pj_dialog_host/src/panel_engine.cpp" line="+37"/>
        <source>Select Folder</source>
        <translation>選擇資料夾</translation>
    </message>
    <message>
        <location line="+36"/>
        <location filename="../../pj_dialog_host/src/panel_engine.cpp" line="-18"/>
        <source>Save File</source>
        <translation>儲存檔案</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/channel_coloring.cpp" line="+97"/>
        <source>Colors:</source>
        <translation>配色：</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Auto range:</source>
        <translation>自動範圍：</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Range min:</source>
        <translation>範圍下限：</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Range max:</source>
        <translation>範圍上限：</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/scene_entities_layer.cpp" line="+974"/>
        <source>SceneEntities decode received no snapshot</source>
        <translation>SceneEntities 解碼未收到快照</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/marker_geometry.cpp" line="+138"/>
        <source>SceneEntities exceeds the limit of %1 distinct frames</source>
        <translation>SceneEntities 超出 %1 個不同座標系的限制</translation>
    </message>
    <message>
        <location line="+54"/>
        <source>SceneEntities exceeds the layer limits (%1 instances, %2 expanded vertices, %3 frames)</source>
        <translation>SceneEntities 超出圖層限制（%1 個執行個體、%2 個展開頂點、%3 個座標系）</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>SceneEntities would retain more than %1 MiB</source>
        <translation>SceneEntities 將占用超過 %1 MiB 的記憶體</translation>
    </message>
    <message>
        <location line="+268"/>
        <source>Not enough memory to build these SceneEntities markers</source>
        <translation>記憶體不足，無法建立這些 SceneEntities 標記</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>SceneEntities conversion failed: %1</source>
        <translation>SceneEntities 轉換失敗：%1</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/mesh_load_queue.cpp" line="+277"/>
        <source>could not start import: %1</source>
        <translation>無法開始匯入：%1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>could not start import</source>
        <translation>無法開始匯入</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>mesh contains no renderable geometry</source>
        <translation>網格不含可繪製的幾何體</translation>
    </message>
    <message>
        <location filename="../../pj_scene_common/src/scene_layer.cpp" line="+113"/>
        <source>error: %1</source>
        <translation>錯誤：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>behind %1 s</source>
        <translation>落後 %1 秒</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>computing…</source>
        <translation>正在計算…</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>computed at %1 s</source>
        <translation>計算於 %1 秒</translation>
    </message>
    <message>
        <location filename="../../pj_widgets/src/StateTransitionsView.cpp" line="+290"/>
        <source>start</source>
        <translation>開始</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>duration</source>
        <translation>持續時間</translation>
    </message>
    <message>
        <location filename="../../pj_widgets/src/Timeline.cpp" line="-320"/>
        <source>Datasets</source>
        <translation>資料集</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Merge the selected datasets</source>
        <translation>合併選取的資料集</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/robot_model_layer.cpp" line="+269"/>
        <source>remote fetch is disabled</source>
        <translation>遠端擷取已停用</translation>
    </message>
</context>
<context>
    <name>SourceConfigVariables</name>
    <message>
        <location filename="../../pj_runtime/src/SourceConfigVariables.cpp" line="+28"/>
        <source>The source configuration has a deployment variable without its &apos;}&apos;: %1</source>
        <translation>資料來源設定中的部署變數缺少「}」：%1</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>The source configuration uses %1, which is not a deployment variable this PlotJuggler knows.</source>
        <translation>資料來源設定使用了 %1，但此 PlotJuggler 無法識別該部署變數。</translation>
    </message>
    <message>
        <location line="+95"/>
        <source>The source configuration uses %1 but is not valid JSON: %2.</source>
        <translation>資料來源設定使用了 %1，但不是有效的 JSON：%2。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>The source configuration uses %1, which only an app opened from an http(s) page can fill in (missing deployment context).</source>
        <translation>資料來源設定使用了 %1，只有從 http(s) 頁面開啟的應用程式才能填入此值（缺少部署環境）。</translation>
    </message>
</context>
<context>
    <name>TimelineWidget</name>
    <message>
        <location filename="../src/ui/TimelineWidget.ui" line="+42"/>
        <source>Use time offset: show time relative to the earliest loaded sample (axis begins at 0) instead of absolute time</source>
        <translation>使用時間偏移，從已載入的最早樣本開始計時，橫軸從 0 開始</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Show time as clock time (HH:mm:ss) instead of seconds</source>
        <translation>以時鐘時間（HH:mm:ss）顯示時間，而非秒數</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Current time</source>
        <translation>目前時間</translation>
    </message>
    <message>
        <location line="+72"/>
        <source>Loop</source>
        <translation>循環播放</translation>
    </message>
    <message>
        <location line="+37"/>
        <source>Start/Stop player (Space)</source>
        <translation>開始或停止播放（空白鍵）</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Playback position</source>
        <translation>播放位置</translation>
    </message>
    <message>
        <location line="+63"/>
        <source>Speed</source>
        <translation>速度</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Rate (speed multiplier)</source>
        <translation>速率（播放倍速）</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Step size</source>
        <translation>步進間隔</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Step size to move the time tracker (use the LEFT/RIGHT arrows)</source>
        <translation>移動時間游標的步進間隔（使用左、右方向鍵）</translation>
    </message>
</context>
<context>
    <name>TitleBar</name>
    <message>
        <location filename="../src/TitleBar.ui" line="+139"/>
        <source>UPDATE</source>
        <translation>更新</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Notifications</source>
        <translation>通知</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>Minimize</source>
        <translation>最小化</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Maximize</source>
        <translation>最大化</translation>
    </message>
    <message>
        <location line="+34"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>ToolboxBanner</name>
    <message>
        <location filename="../src/ToolboxBanner.ui" line="+46"/>
        <source>Move to docked panel</source>
        <translation>移至停駐面板</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Move to a tab</source>
        <translation>移至分頁</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Move to a floating window</source>
        <translation>移至浮動視窗</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>WelcomePresetsDialog</name>
    <message>
        <location filename="../src/WelcomePresetsDialog.ui" line="+32"/>
        <source>Explore PlotJuggler with a sample dataset and its ready-made layout, or open your own files.</source>
        <translation>透過範例資料集及其現成的版面配置探索 PlotJuggler，或開啟您自己的檔案。</translation>
    </message>
    <message>
        <location line="+82"/>
        <source>Retry</source>
        <translation>重試</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Upload your own…</source>
        <translation>上傳自己的檔案…</translation>
    </message>
</context>
<context>
    <name>XYCurveDialog</name>
    <message>
        <location filename="../../pj_plotting/widget/src/XYCurveDialog.ui" line="+19"/>
        <source>X axis</source>
        <translation>X 軸</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Swap the X and Y series</source>
        <translation>交換 X 和 Y 序列</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Swap</source>
        <translation>交換</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Y axis</source>
        <translation>Y 軸</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Name</source>
        <translation>名稱</translation>
    </message>
</context>
<context>
    <name>ads::CAutoHideTab</name>
    <message>
        <location filename="../src/BundledAdsTranslationKeys.h" line="+1"/>
        <source>Detach</source>
        <translation>分離</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin To...</source>
        <translation>固定到…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Top</source>
        <translation>頂部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Left</source>
        <translation>左側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Right</source>
        <translation>右側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Bottom</source>
        <translation>底部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Unpin (Dock)</source>
        <translation>取消固定（停駐）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
</context>
<context>
    <name>ads::CDockAreaTitleBar</name>
    <message>
        <location line="+1"/>
        <source>Detach</source>
        <translation>分離</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Detach Group</source>
        <translation>分離分組</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Unpin (Dock)</source>
        <translation>取消固定（停駐）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin Group</source>
        <translation>固定分組</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin Group To...</source>
        <translation>將分組固定到…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Top</source>
        <translation>頂部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Left</source>
        <translation>左側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Right</source>
        <translation>右側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Bottom</source>
        <translation>底部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Minimize</source>
        <translation>最小化</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close Group</source>
        <translation>關閉分組</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close Other Groups</source>
        <translation>關閉其他分組</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin Active Tab (Press Ctrl to Pin Group)</source>
        <translation>固定目前分頁（按 Ctrl 固定分組）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close Active Tab</source>
        <translation>關閉目前分頁</translation>
    </message>
</context>
<context>
    <name>ads::CDockManager</name>
    <message>
        <location line="+1"/>
        <source>Show View</source>
        <translation>顯示檢視</translation>
    </message>
</context>
<context>
    <name>ads::CDockWidgetTab</name>
    <message>
        <location line="+1"/>
        <source>Detach</source>
        <translation>分離</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin</source>
        <translation>固定</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Pin To...</source>
        <translation>固定到…</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Top</source>
        <translation>頂部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Left</source>
        <translation>左側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Right</source>
        <translation>右側</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Bottom</source>
        <translation>底部</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close</source>
        <translation>關閉</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Close Others</source>
        <translation>關閉其他分頁</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::DepthCloudLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/depth_cloud_layer.cpp" line="+72"/>
        <source>Decoded depth image exceeds the %1-pixel limit</source>
        <translation>解碼後的深度影像超出 %1 像素限制</translation>
    </message>
    <message>
        <location line="+221"/>
        <source>Colormap:</source>
        <translation>色彩對映：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Point size:</source>
        <translation>點大小：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Min depth:</source>
        <translation>最小深度：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Max depth:</source>
        <translation>最大深度：</translation>
    </message>
    <message>
        <location line="+84"/>
        <source>compressedDepth PNG decode failed</source>
        <translation>compressedDepth PNG 解碼失敗</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>compressedDepth image is empty</source>
        <translation>compressedDepth 影像為空</translation>
    </message>
    <message>
        <location line="+15"/>
        <location line="+241"/>
        <source>Not a depth image (encoding &apos;%1&apos;)</source>
        <translation>不是深度影像（編碼為「%1」）</translation>
    </message>
    <message>
        <location line="-80"/>
        <source>No CameraInfo intrinsics for frame &apos;%1&apos;</source>
        <translation>沒有座標系「%1」對應的 CameraInfo 相機內部參數</translation>
    </message>
    <message>
        <location line="+70"/>
        <source>DepthCloud has %1 points; only %2 remain in this view&apos;s budget</source>
        <translation>深度點雲包含 %1 個點；此檢視的剩餘配額僅為 %2 個點</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Depth image payload is %1 MiB; the limit is %2 MiB</source>
        <translation>深度影像的資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Depth image dimensions exceed the %1-pixel limit</source>
        <translation>深度影像尺寸超出 %1 像素限制</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>Depth image contains no valid pixels in the selected range</source>
        <translation>深度影像在所選範圍內沒有有效像素</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Not enough memory to build this DepthCloud</source>
        <translation>記憶體不足，無法建置此深度點雲</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>DepthCloud conversion failed: %1</source>
        <translation>深度點雲轉換失敗：%1</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::GridMapLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/grid_map_layer.cpp" line="+248"/>
        <source>Elevation field &apos;%1&apos; not found; using %2</source>
        <translation>未找到高程欄位「%1」；將使用%2</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>a flat plane</source>
        <translation>平面</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Color field &apos;%1&apos; not found</source>
        <translation>未找到顏色欄位「%1」</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Grid map has no scalar field to display</source>
        <translation>網格地圖沒有可顯示的純量欄位</translation>
    </message>
    <message>
        <location line="+47"/>
        <source>Grid map decode failed: %1</source>
        <translation>網格地圖解碼失敗：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Grid map decode returned an object of another type</source>
        <translation>網格地圖解碼傳回了其他型別的物件</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Invalid grid map: %1</source>
        <translation>網格地圖無效：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Grid map too large to display: %1 cells</source>
        <translation>網格地圖過大，無法顯示：%1 個格子</translation>
    </message>
    <message>
        <location line="+191"/>
        <source>None</source>
        <translation>無</translation>
    </message>
    <message>
        <location line="+21"/>
        <source>Elevation:</source>
        <translation>高程：</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Color by:</source>
        <translation>著色依據：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Lighting:</source>
        <translation>光照：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::MeshDiagnostics</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/mesh_import.h" line="+99"/>
        <source>mesh import threw: %1</source>
        <translation>網格匯入時發生例外：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>mesh import threw an unknown exception</source>
        <translation>網格匯入時發生未知例外</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/src/mesh_loader.cpp" line="+357"/>
        <source>assimp returned no scene for %1</source>
        <translation>Assimp 未傳回 %1 的場景</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>model exceeds structure limits in %1 (%2 materials, %3 nodes, depth %4)</source>
        <translation>%1 中的模型超過結構限制（%2 個材質、%3 個節點、深度 %4）</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>model has an invalid or over-limit node graph in %1</source>
        <translation>%1 中的模型節點圖無效或超過限制</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>model has an invalid mesh reference in %1</source>
        <translation>%1 中的模型包含無效的網格參照</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>model vertex count overflow in %1</source>
        <translation>%1 中的模型頂點數量溢位</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>model index count overflow in %1</source>
        <translation>%1 中的模型索引數量溢位</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>model exceeds geometry limits in %1 (%2 vertices, %3 indices, %4 submeshes)</source>
        <translation>%1 中的模型超過幾何體限制（%2 個頂點、%3 個索引、%4 個子網格）</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>model exceeds the embedded-texture limit in %1</source>
        <translation>%1 中的模型超過內嵌貼圖限制</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>no renderable geometry in %1</source>
        <translation>%1 中沒有可算繪的幾何體</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>model would retain more than %1 MiB</source>
        <translation>模型保留的資料將超過 %1 MiB</translation>
    </message>
    <message>
        <location line="+28"/>
        <location line="+35"/>
        <source>model source exceeds the %1 MiB limit</source>
        <translation>模型來源資料超出 %1 MiB 上限</translation>
    </message>
    <message>
        <location line="-24"/>
        <source>assimp failed to import %1</source>
        <translation>Assimp 無法匯入 %1</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>mesh import of %1 threw: %2</source>
        <translation>匯入網格 %1 時發生例外：%2</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>mesh import of %1 threw an unknown exception</source>
        <translation>匯入網格 %1 時發生未知例外</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>assimp failed to import %1 buffer</source>
        <translation>Assimp 無法匯入 %1 緩衝區</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>mesh import of %1 buffer threw: %2</source>
        <translation>匯入 %1 緩衝區中的網格時發生例外：%2</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>mesh import of %1 buffer threw an unknown exception</source>
        <translation>匯入 %1 緩衝區中的網格時發生未知例外</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::MeshMapLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/mesh_map_layer.cpp" line="+227"/>
        <source>Mesh map decode failed: %1</source>
        <translation>模型網格地圖解碼失敗：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Mesh map decode returned an object of another type</source>
        <translation>模型網格地圖解碼傳回了其他類型的物件</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Invalid mesh map: %1</source>
        <translation>無效的模型網格地圖：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Mesh map has a non-finite origin pose</source>
        <translation>模型網格地圖的原點位姿包含非有限值</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Mesh map too large to display: %1 faces (limit %2)</source>
        <translation>模型網格地圖過大，無法顯示：%1 個面（上限 %2）</translation>
    </message>
    <message>
        <location line="+148"/>
        <source>not a valid MeshMapUpdate</source>
        <translation>不是有效的 MeshMapUpdate</translation>
    </message>
    <message numerus="yes">
        <location line="+10"/>
        <source>%n mesh map update(s) lost: source re-read failed</source>
        <translation>
            <numerusform>遺失了 %n 次模型網格地圖更新：重新讀取資料來源失敗</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+5"/>
        <source>%n mesh map update(s) for another geometry were skipped</source>
        <translation>
            <numerusform>已跳過針對其他幾何結構的 %n 次模型網格地圖更新</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+1"/>
        <source>%n mesh map update(s) were skipped: %1</source>
        <translation>
            <numerusform>已跳過 %n 次模型網格地圖更新：%1</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+4"/>
        <source>%n update patch(es) did not fit the map and were skipped</source>
        <translation>
            <numerusform>%n 個更新補丁與地圖不匹配，已跳過</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+5"/>
        <source>%n sparse update index(es) named elements the map does not have</source>
        <translation>
            <numerusform>%n 個稀疏更新索引指向地圖中不存在的元素</numerusform>
        </translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Color source &apos;%1&apos; not found</source>
        <translation>找不到顏色來源「%1」</translation>
    </message>
    <message>
        <location line="+269"/>
        <source>Vertex color</source>
        <translation>頂點顏色</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Solid</source>
        <translation>純色</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>%1 (vertex)</source>
        <translation>%1（頂點）</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Color by:</source>
        <translation>著色依據：</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Lighting:</source>
        <translation>光照：</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Links:</source>
        <translation>連線：</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::OccupancyGridLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/occupancy_grid_layer.cpp" line="+298"/>
        <source>Occupancy-grid payload is %1 MiB; the limit is %2 MiB</source>
        <translation>佔據網格的資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Occupancy grid could not be decoded: %1</source>
        <translation>無法解碼佔據網格：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>This layer accepts OccupancyGrid base samples only</source>
        <translation>此圖層僅接受 OccupancyGrid 基礎資料樣本</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Occupancy grid is %1 x %2; the limit is %3 cells and %4 per dimension</source>
        <translation>佔據網格大小為 %1 x %2；上限為 %3 個格子，且每個維度不超過 %4</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Occupancy grid has an invalid resolution or origin pose</source>
        <translation>佔據網格的解析度或原點位姿無效</translation>
    </message>
    <message>
        <location line="+40"/>
        <source>Occupancy update lost: source re-read failed</source>
        <translation>佔據網格更新遺失：重新讀取資料來源失敗</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Occupancy update payload exceeds the %1 MiB sample limit</source>
        <translation>佔據網格更新的資料大小超出單個樣本的 %1 MiB 上限</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Occupancy update could not be decoded and was skipped: %1</source>
        <translation>無法解碼佔據網格更新，已跳過：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>A paired update sample was not OccupancyGridUpdate and was skipped</source>
        <translation>配對的更新樣本不是 OccupancyGridUpdate，已跳過</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Occupancy update data was shorter than its declared rectangle and was skipped</source>
        <translation>佔據網格更新的資料不足以填充其宣告的矩形區域，已跳過</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Occupancy updates in this seek window exceed the %1 MiB limit</source>
        <translation>此定位視窗內的佔據網格更新超出 %1 MiB 上限</translation>
    </message>
    <message>
        <location line="+164"/>
        <source>Layer needs %1 occupancy cells; only %2 remain in this view&apos;s budget</source>
        <translation>圖層需要 %1 個佔據網格格子；此檢視的剩餘配額僅為 %2 個</translation>
    </message>
    <message>
        <location line="+58"/>
        <source>Map (grayscale)</source>
        <translation>地圖（灰階）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Costmap</source>
        <translation>代價地圖</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Colors:</source>
        <translation>配色：</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::PointCloudLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/pointcloud_layer.cpp" line="+101"/>
        <source>Cloud has %1 points; the limit is %2</source>
        <translation>點雲包含 %1 個點；上限為 %2 個點</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Cloud payload is %1 MiB; the limit is %2 MiB</source>
        <translation>點雲的資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+336"/>
        <source>sphere</source>
        <translation>球體</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>point</source>
        <translation>點</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>cube</source>
        <translation>立方體</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Shape:</source>
        <translation>形狀：</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Point size:</source>
        <translation>點大小：</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Solid</source>
        <translation>純色</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>RGB</source>
        <translation>RGB</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Field: %1</source>
        <translation>欄位：%1</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Color type:</source>
        <translation>著色方式：</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Color config:</source>
        <translation>顏色設定：</translation>
    </message>
    <message>
        <location line="+36"/>
        <source>Invert colormap</source>
        <translation>反轉色彩對映</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Per-point color</source>
        <translation>逐點顏色</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>auto</source>
        <translation>自動</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Range:</source>
        <translation>範圍：</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Range Min:</source>
        <translation>範圍下限：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Range Max:</source>
        <translation>範圍上限：</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Show/hide points outside the range</source>
        <translation>顯示或隱藏範圍外的點</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Outside range:</source>
        <translation>範圍外：</translation>
    </message>
    <message>
        <location line="+407"/>
        <source>Malformed point cloud was rejected</source>
        <translation>已拒絕格式錯誤的點雲</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Not enough memory to convert this point cloud</source>
        <translation>記憶體不足，無法轉換此點雲</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Point cloud contains no finite positions</source>
        <translation>點雲中沒有座標為有限值的點</translation>
    </message>
    <message>
        <location line="+95"/>
        <location line="+236"/>
        <source>Point cloud could not be decoded: %1</source>
        <translation>無法解碼點雲：%1</translation>
    </message>
    <message>
        <location line="-222"/>
        <location line="+238"/>
        <source>Point-cloud sample has an unexpected canonical type</source>
        <translation>點雲樣本的規範類型與預期不符</translation>
    </message>
    <message>
        <location line="-226"/>
        <source>Compressed cloud payload is %1 MiB; the limit is %2 MiB</source>
        <translation>壓縮點雲的資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+74"/>
        <source>Compressed point cloud could not be decoded: %1</source>
        <translation>無法解碼壓縮點雲：%1</translation>
    </message>
    <message>
        <location line="+75"/>
        <source>Layer has %1 finite points; only %2 remain in this view&apos;s budget</source>
        <translation>圖層包含 %1 個座標為有限值的點；此檢視的剩餘配額僅為 %2 個點</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::PosesInFrameLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/poses_in_frame_layer.cpp" line="+310"/>
        <source>Pose payload is %1 MiB; the limit is %2 MiB</source>
        <translation>位姿資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Pose array could not be decoded: %1</source>
        <translation>無法解碼位姿陣列：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>This layer accepts PosesInFrame samples only</source>
        <translation>此圖層僅接受 PosesInFrame 樣本</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Pose array has %1 poses; the limit is %2</source>
        <translation>位姿陣列包含 %1 個位姿；上限為 %2 個</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Not enough memory to expand this pose array</source>
        <translation>記憶體不足，無法展開此位姿陣列</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Pose-array expansion failed: %1</source>
        <translation>位姿陣列展開失敗：%1</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Pose array contains no finite poses</source>
        <translation>位姿陣列中沒有各分量均為有限值的位姿</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Non-finite poses were skipped</source>
        <translation>已跳過包含非有限值的位姿</translation>
    </message>
    <message>
        <location line="+82"/>
        <source>Layer needs %1 pose arrows; only %2 remain in this view&apos;s budget</source>
        <translation>圖層需要 %1 個位姿箭頭；此檢視的剩餘配額僅為 %2 個</translation>
    </message>
    <message>
        <location line="+120"/>
        <source>Arrow length (m):</source>
        <translation>箭頭長度（公尺）：</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>X Arrow only:</source>
        <translation>僅顯示 X 軸箭頭：</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Override color</source>
        <translation>自訂顏色</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Color</source>
        <translation>顏色</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Override color:</source>
        <translation>自訂顏色：</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Trace this topic&apos;s pose across the whole time range</source>
        <translation>追蹤此主題在整個時間範圍內的位姿軌跡</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Trail:</source>
        <translation>軌跡：</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::RobotModelLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/robot_model_layer.cpp" line="+22"/>
        <source>Robot model</source>
        <translation>機器人模型</translation>
    </message>
    <message>
        <location line="+345"/>
        <source>Topic</source>
        <translation>主題</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>File</source>
        <translation>檔案</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>URL</source>
        <translation>URL</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Source</source>
        <translation>來源</translation>
    </message>
    <message>
        <location line="+13"/>
        <location line="+148"/>
        <source>No robot description topic in this dataset</source>
        <translation>此資料集中沒有機器人描述主題</translation>
    </message>
    <message>
        <location line="-120"/>
        <source>Browse for a URDF file</source>
        <translation>瀏覽並選擇 URDF 檔案</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>A browser layout cannot reopen a host file automatically. Remove this row and select the URDF again.</source>
        <translation>瀏覽器版面配置無法自動重新開啟本機檔案。請移除此列，再重新選取 URDF。</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Fetch the URDF from this URL</source>
        <translation>從此 URL 取得 URDF</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Locate...</source>
        <translation>尋找…</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Retry</source>
        <translation>重試</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Status</source>
        <translation>狀態</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>e.g. robot1/</source>
        <translation>例如 robot1/</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Frame prefix</source>
        <translation>座標系前綴</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Auto</source>
        <translation>自動</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Visual</source>
        <translation>外觀模型</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Collision</source>
        <translation>碰撞模型</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Display mode</source>
        <translation>顯示模式</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Color</source>
        <translation>顏色</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Ignore COLLADA up_axis</source>
        <translation>忽略 COLLADA 的 up_axis</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Mesh resolution</source>
        <translation>網格資源解析</translation>
    </message>
    <message>
        <location line="+74"/>
        <source>Open URDF</source>
        <translation>開啟 URDF</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>URDF files (*.urdf *.xml);;All files (*)</source>
        <translation>URDF 檔案 (*.urdf *.xml);;所有檔案 (*)</translation>
    </message>
    <message>
        <location line="+26"/>
        <source>Select your workspace or the folder that contains your robot packages</source>
        <translation>選取工作區或包含機器人套件的資料夾</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Package &apos;%1&apos; not found under &apos;%2&apos; - expected a folder named &apos;%1&apos;</source>
        <translation>在「%2」下找不到套件「%1」：應有名為「%1」的資料夾</translation>
    </message>
    <message>
        <location line="+51"/>
        <location line="+263"/>
        <source>No parser for %1</source>
        <translation>沒有適用於 %1 的解析器</translation>
    </message>
    <message>
        <location line="-57"/>
        <source>Select the local URDF again; browser layouts cannot retain host-file access</source>
        <translation>請重新選擇本機 URDF；瀏覽器版面配置無法保留對本機檔案的存取權限</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Failed to read URDF: %1</source>
        <translation>讀取 URDF 失敗：%1</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Only http(s) URDF URLs are supported in the browser</source>
        <translation>瀏覽器僅支援使用 http(s) 的 URDF URL</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Fetching %1</source>
        <translation>正在取得 %1</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Fetch failed (%1)</source>
        <translation>取得失敗（%1）</translation>
    </message>
    <message>
        <location line="+30"/>
        <source>Waiting for %1...</source>
        <translation>正在等待 %1…</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Parse error: %1</source>
        <translation>解析錯誤：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Parse error: parser did not return RobotDescription</source>
        <translation>解析錯誤：解析器未傳回 RobotDescription</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>robot_description exceeds the %1 MiB limit</source>
        <translation>robot_description 超出 %1 MiB 上限</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Format &apos;%1&apos; is not supported — only URDF</source>
        <translation>不支援「%1」格式；僅支援 URDF</translation>
    </message>
    <message>
        <location line="+40"/>
        <source>URDF: %1</source>
        <translation>URDF：%1</translation>
    </message>
    <message>
        <location line="+63"/>
        <source>mesh would exceed the layer memory limit</source>
        <translation>網格將超出單圖層的記憶體上限</translation>
    </message>
    <message numerus="yes">
        <location line="+80"/>
        <source>  •  %n mesh load(s) failed (not drawn): %1</source>
        <translation>
            <numerusform>  •  %n 個網格載入失敗（未繪製）：%1</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+3"/>
        <source>  •  %n mesh file(s) on other origins blocked: enable pj_scene3d/allow_remote_model_fetch to allow</source>
        <translation>
            <numerusform>  •  已封鎖 %n 個來自其他來源的網格檔案；啟用 pj_scene3d/allow_remote_model_fetch 可允許存取</numerusform>
        </translation>
    </message>
    <message>
        <location line="+17"/>
        <source>  •  %1/%2 meshes</source>
        <translation>  •  %1/%2 個網格</translation>
    </message>
    <message numerus="yes">
        <location line="+10"/>
        <source>  •  %n mesh reference(s) unavailable in the browser sandbox (not drawn)</source>
        <translation>
            <numerusform>  •  %n 個網格參照在瀏覽器沙箱中不可用（未繪製）</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+85"/>
        <source>  •  %n network share ref(s) refused</source>
        <translation>
            <numerusform>  •  已拒絕 %n 個網路共用參照</numerusform>
        </translation>
    </message>
    <message>
        <location line="-100"/>
        <source>  •  %1/%2 meshes  •  %3 packages unresolved</source>
        <translation>  •  %1/%2 個網格  •  %3 個套件尚未解析</translation>
    </message>
    <message numerus="yes">
        <location line="+13"/>
        <source>  •  %n mesh reference(s) unresolved; URL/package paths must be CORS-accessible</source>
        <translation>
            <numerusform>  •  %n 個網格參照尚未解析；URL/套件路徑必須允許 CORS 跨來源存取</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+81"/>
        <source>  •  %n http ref(s) blocked (file-source URDF)</source>
        <translation>
            <numerusform>  •  已阻止 %n 個 HTTP 參照（URDF 來源為檔案）</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <location line="+3"/>
        <source>  •  %n absolute path(s) missing</source>
        <translation>
            <numerusform>  •  %n 個絕對路徑不存在</numerusform>
        </translation>
    </message>
</context>
<context>
    <name>pj::scene3d::SceneEntitiesLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/scene_entities_layer.cpp" line="-595"/>
        <source>SceneEntities could not be decoded: %1</source>
        <translation>無法解碼 SceneEntities：%1</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Object parser returned the wrong type for SceneEntities</source>
        <translation>物件解析器為 SceneEntities 傳回了錯誤的型別</translation>
    </message>
    <message>
        <location line="+40"/>
        <source>SceneEntities payload is %1 MiB; the limit is %2 MiB</source>
        <translation>SceneEntities 資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+61"/>
        <source>SceneEntities model state would retain more than %1 MiB</source>
        <translation>SceneEntities 模型狀態保留的資料將超過 %1 MiB</translation>
    </message>
    <message>
        <location line="+25"/>
        <source>A SceneEntities model snapshot exceeds the %1 MiB payload limit</source>
        <translation>SceneEntities 模型快照超出 %1 MiB 資料大小上限</translation>
    </message>
    <message>
        <location line="+31"/>
        <location line="+51"/>
        <source>A SceneEntities model snapshot was lost: source re-read failed</source>
        <translation>SceneEntities 模型快照遺失：重新讀取資料來源失敗</translation>
    </message>
    <message>
        <location line="+146"/>
        <source>(embedded model)</source>
        <translation>（嵌入式模型）</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>model has neither embedded data nor a URL</source>
        <translation>模型既沒有嵌入資料，也沒有 URL</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>model source exceeds the %1 MiB limit</source>
        <translation>模型來源資料超出 %1 MiB 上限</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>cannot resolve the package:// reference</source>
        <translation>無法解析 package:// 參照</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>package &apos;%1&apos; not found in the mesh search folders</source>
        <translation>在網格搜尋資料夾中找不到套件「%1」</translation>
    </message>
    <message>
        <location line="+58"/>
        <source>model would exceed the %1 MiB layer memory limit</source>
        <translation>模型將超出單圖層的 %1 MiB 記憶體上限</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>could not retain model: %1</source>
        <translation>無法保留模型：%1</translation>
    </message>
    <message>
        <location line="+48"/>
        <source>Failed to fetch %1: %2</source>
        <translation>取得 %1 失敗：%2</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Failed to load model %1: %2</source>
        <translation>載入模型 %1 失敗：%2</translation>
    </message>
    <message numerus="yes">
        <location line="+8"/>
        <source>Remote model fetch is disabled — %n model URL(s) blocked. Enable pj_scene3d/allow_remote_model_fetch to allow.</source>
        <translation>
            <numerusform>已停用遠端模型取得，已阻止 %n 個模型 URL。啟用 pj_scene3d/allow_remote_model_fetch 可允許取得。</numerusform>
        </translation>
    </message>
    <message>
        <location line="+155"/>
        <source>SceneEntities has more than %1 live model draws</source>
        <translation>SceneEntities 目前所需的模型繪製呼叫超過 %1 次</translation>
    </message>
    <message numerus="yes">
        <location line="+2"/>
        <source>Skipped %n model(s) with an invalid pose or scale</source>
        <translation>
            <numerusform>已跳過 %n 個位姿或縮放無效的模型</numerusform>
        </translation>
    </message>
    <message>
        <location line="+27"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Override color</source>
        <translation>自訂顏色</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Color</source>
        <translation>顏色</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Override color:</source>
        <translation>自訂顏色：</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Wireframe:</source>
        <translation>線框：</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::SceneViewWidget</name>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/gridmap_rhi_pass.cpp" line="+188"/>
        <source>Grid map %1 x %2 exceeds this GPU&apos;s texture or draw limits</source>
        <translation>網格地圖 %1 × %2 超過此 GPU 的貼圖或繪製限制</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Could not create the grid-map uniform buffer</source>
        <translation>無法建立網格地圖的 uniform 緩衝區</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Could not allocate the grid-map textures</source>
        <translation>無法配置網格地圖貼圖</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Could not create grid-map shader bindings</source>
        <translation>無法建立網格地圖的著色器繫結</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/marker_rhi_pass.cpp" line="+451"/>
        <source>Marker instance accounting overflowed the view limit</source>
        <translation>標記執行個體計數超出檢視上限</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Markers need %1 submitted instances and %2 streamed vertices; the layer limits are %3 and %4</source>
        <translation>標記需要提交 %1 個執行個體並串流傳輸 %2 個頂點；單圖層的上限分別為 %3 和 %4</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Markers need %1 instances and %2 streamed vertices; only %3 and %4 remain in this view&apos;s budget</source>
        <translation>標記需要 %1 個執行個體和 %2 個串流傳輸頂點；此檢視的剩餘配額分別僅為 %3 和 %4</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/meshmap_rhi_pass.cpp" line="+195"/>
        <source>Could not allocate the mesh-map vertex buffers</source>
        <translation>無法配置模型網格地圖頂點緩衝區</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Could not allocate the mesh-map colour buffer</source>
        <translation>無法配置模型網格地圖顏色緩衝區</translation>
    </message>
    <message>
        <location line="+124"/>
        <source>Could not create the mesh-map uniform buffers</source>
        <translation>無法建立模型網格地圖 uniform 緩衝區</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Could not create mesh-map shader bindings</source>
        <translation>無法建立模型網格地圖著色器綁定</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/model_rhi_pass.cpp" line="+298"/>
        <source>Models need %1 draws and %2 triangles; the layer limits are %3 and %4</source>
        <translation>模型需要 %1 次繪製呼叫和 %2 個三角形；單圖層的上限分別為 %3 和 %4</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Models need %1 draws and %2 triangles; the remaining view budget is %3 and %4</source>
        <translation>模型需要 %1 次繪製呼叫和 %2 個三角形；檢視的剩餘配額分別為 %3 和 %4</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Model shadows exceed this view&apos;s draw/triangle budget</source>
        <translation>模型陰影超出此檢視的繪製呼叫/三角形配額</translation>
    </message>
    <message>
        <location line="+124"/>
        <source>Could not allocate a model wireframe buffer</source>
        <translation>無法配置模型線框緩衝區</translation>
    </message>
    <message>
        <location line="+419"/>
        <location line="+147"/>
        <source>Could not create model material bindings</source>
        <translation>無法建立模型材質繫結</translation>
    </message>
    <message>
        <location line="-117"/>
        <source>A model GPU buffer exceeds the 4 GiB buffer limit</source>
        <translation>模型 GPU 緩衝區超出 4 GiB 緩衝區上限</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Could not allocate model GPU buffers</source>
        <translation>無法配置模型的 GPU 緩衝區</translation>
    </message>
    <message>
        <location line="+28"/>
        <location line="+23"/>
        <location line="+5"/>
        <source>A model exceeds the decoded-texture limit</source>
        <translation>模型超出解碼後貼圖的限制</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Could not decode a model material texture</source>
        <translation>無法解碼模型材質貼圖</translation>
    </message>
    <message>
        <location line="+22"/>
        <source>Could not allocate a model material texture</source>
        <translation>無法配置模型材質貼圖</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/occupancy_rhi_pass.cpp" line="+205"/>
        <source>Occupancy grid is %1 x %2; this GPU supports textures up to %3 x %3</source>
        <translation>佔據網格大小為 %1 x %2；此 GPU 最大支援 %3 x %3 的貼圖</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>Could not create the occupancy-grid uniform buffer</source>
        <translation>無法建立佔據網格的 uniform 緩衝區</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Could not allocate the occupancy-grid texture</source>
        <translation>無法配置佔據網格貼圖</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Could not create occupancy-grid shader bindings</source>
        <translation>無法建立佔據網格的著色器繫結</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/passes/voxel_rhi_pass.cpp" line="+232"/>
        <source>Could not create the voxel-grid uniform buffer</source>
        <translation>無法建立體素網格的 uniform 緩衝區</translation>
    </message>
    <message>
        <location line="+23"/>
        <source>Could not allocate the voxel-grid 3D texture</source>
        <translation>無法配置體素網格的三維貼圖</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Could not create voxel-grid shader bindings</source>
        <translation>無法建立體素網格的著色器繫結</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>The voxel-grid renderer is not available</source>
        <translation>體素網格算繪器不可用</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>This GPU does not support 3D textures</source>
        <translation>此 GPU 不支援三維貼圖</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Voxel grid is %1 x %2 x %3; this GPU supports 3D textures up to %4 per dimension</source>
        <translation>體素網格大小為 %1 x %2 x %3；此 GPU 支援的三維貼圖每個維度最大為 %4</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/scene_view_widget_rhi.cpp" line="+322"/>
        <source>Scene3D has no graphics device: Qt could not create a QRhi for this window</source>
        <translation>Scene3D 沒有圖形裝置：Qt 無法為此視窗建立 QRhi</translation>
    </message>
    <message>
        <location line="+518"/>
        <source>The view overlays (corner axes, HUD, frame labels) are unavailable</source>
        <translation>檢視疊加內容（角落座標軸、HUD、座標系標籤）無法使用</translation>
    </message>
    <message>
        <location line="+155"/>
        <source>Scene3D cannot render with %1: its %2 could not be created</source>
        <translation>Scene3D 無法使用 %1 算繪：無法建立其 %2</translation>
    </message>
    <message>
        <location line="+133"/>
        <source>A scene pipeline has no HDR variant on this GPU</source>
        <translation>此 GPU 上的場景管線沒有 HDR 版本</translation>
    </message>
    <message>
        <location line="+275"/>
        <source>Could not allocate the shadow instance buffer</source>
        <translation>無法配置陰影執行個體緩衝區</translation>
    </message>
    <message>
        <location filename="../../pj_scene3D/widgets/rhi/scene_view_widget_rhi_quality.cpp" line="+174"/>
        <location line="+65"/>
        <source>Could not create the shadow receiver pipeline</source>
        <translation>無法建立陰影接收管線</translation>
    </message>
    <message>
        <location line="-46"/>
        <source>A %1 x %1 shadow map exceeds this GPU&apos;s %2-pixel texture limit</source>
        <translation>%1 x %1 的陰影貼圖超出此 GPU 的貼圖上限（%2 像素）</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>This GPU does not support sampled D32F render targets</source>
        <translation>此 GPU 不支援可取樣的 D32F 算繪目標</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Could not allocate the shadow depth texture</source>
        <translation>無法配置陰影深度貼圖</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Could not create the shadow render target</source>
        <translation>無法建立陰影算繪目標</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Could not allocate the shadow bindings</source>
        <translation>無法配置陰影繫結</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Could not create the shadow resource bindings</source>
        <translation>無法建立陰影資源繫結</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Could not create the shadow depth pipeline</source>
        <translation>無法建立陰影深度管線</translation>
    </message>
    <message>
        <location line="+93"/>
        <source>The HDR depth replay is not ready for SSAO</source>
        <translation>HDR 深度重繪尚未就緒，無法用於 SSAO</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Could not preserve the replay coverage for SSAO</source>
        <translation>無法為 SSAO 保留重繪覆蓋資訊</translation>
    </message>
    <message>
        <location line="+11"/>
        <source>Could not create the SSAO bindings</source>
        <translation>無法建立 SSAO 繫結</translation>
    </message>
    <message>
        <location line="+20"/>
        <source>Could not create the SSAO pipeline</source>
        <translation>無法建立 SSAO 管線</translation>
    </message>
    <message>
        <location line="+44"/>
        <source>The HDR depth replay is not ready for EDL</source>
        <translation>HDR 深度重繪尚未就緒，無法用於 EDL</translation>
    </message>
    <message>
        <location line="+9"/>
        <location line="+18"/>
        <source>Could not create the EDL mesh-mask pipelines</source>
        <translation>無法建立 EDL 網格遮罩管線</translation>
    </message>
    <message>
        <location line="-4"/>
        <source>Could not preserve the depth replay for the EDL mesh mask</source>
        <translation>無法為 EDL 網格遮罩保留深度重繪</translation>
    </message>
    <message>
        <location line="+33"/>
        <source>Software rendering (%1): reduced 3D quality</source>
        <translation>軟體算繪（%1）：三維畫質已降低</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>This GPU does not support 4x multisample renderbuffers</source>
        <translation>此 GPU 不支援 4 倍多重取樣算繪緩衝區</translation>
    </message>
    <message>
        <location line="+5"/>
        <source>This GPU does not support the RGBA16F/D32F/RGBA8 HDR attachments</source>
        <translation>此 GPU 不支援 RGBA16F/D32F/RGBA8 格式的 HDR 附件</translation>
    </message>
    <message>
        <location line="+31"/>
        <source>The %1 x %2 Scene3D view exceeds this GPU&apos;s %3-pixel texture limit</source>
        <translation>%1 x %2 的三維場景檢視超出此 GPU 的貼圖上限（%3 像素）</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>The %1 x %2 Scene3D HDR chain needs %3 MiB; this view&apos;s limit is %4 MiB</source>
        <translation>%1 x %2 的 Scene3D HDR 處理鏈需要 %3 MiB；此檢視的上限為 %4 MiB</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Live Scene3D HDR views would exceed their shared %1 MiB GPU limit</source>
        <translation>目前 Scene3D HDR 檢視將超出共用的 %1 MiB GPU 記憶體上限</translation>
    </message>
    <message>
        <location line="+15"/>
        <source>Could not allocate the HDR presentation bindings</source>
        <translation>無法配置 HDR 呈現繫結</translation>
    </message>
    <message>
        <location line="+17"/>
        <location line="+10"/>
        <source>Could not allocate the HDR color and depth-replay chain</source>
        <translation>無法配置 HDR 顏色與深度重繪處理鏈</translation>
    </message>
    <message>
        <location line="+19"/>
        <source>Could not create the multisample HDR color target and resolve</source>
        <translation>無法建立多重取樣 HDR 顏色目標及其解析目標</translation>
    </message>
    <message>
        <location line="+14"/>
        <source>Could not create the single-sample coverage/depth replay target</source>
        <translation>無法建立單一取樣覆蓋資訊／深度重繪目標</translation>
    </message>
    <message>
        <location line="+16"/>
        <source>Could not create the HDR presentation bindings</source>
        <translation>無法建立 HDR 呈現繫結</translation>
    </message>
    <message>
        <location line="+24"/>
        <source>Could not create the HDR presentation pipeline</source>
        <translation>無法建立 HDR 呈現管線</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::TrailLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/trail_layer.cpp" line="+45"/>
        <location line="+178"/>
        <source>Trail: %1</source>
        <translation>軌跡：%1</translation>
    </message>
    <message>
        <location line="-177"/>
        <location line="+178"/>
        <source>Trail: topic %1</source>
        <translation>軌跡：主題 %1</translation>
    </message>
    <message>
        <location line="+48"/>
        <location line="+60"/>
        <source>waiting for TF</source>
        <translation>正在等待 TF</translation>
    </message>
    <message>
        <location line="+139"/>
        <source>no motion samples for &apos;%1&apos;</source>
        <translation>沒有「%1」的運動樣本</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>&apos;%1&apos; is not connected to fixed frame &apos;%2&apos;</source>
        <translation>「%1」未連接至固定座標系「%2」</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>pose data could not be decoded (%1 message(s) failed)</source>
        <translation>無法解碼位姿資料（%1 則訊息解碼失敗）</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>waiting for pose samples</source>
        <translation>正在等待位姿樣本</translation>
    </message>
    <message>
        <location line="+154"/>
        <source>topic %1</source>
        <translation>主題 %1</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Tracks:</source>
        <translation>追蹤物件：</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Thickness (px):</source>
        <translation>線寬（像素）：</translation>
    </message>
    <message>
        <location line="+54"/>
        <source>Past color:</source>
        <translation>過去軌跡顏色：</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Show/hide the path before the current time</source>
        <translation>顯示或隱藏目前時間之前的軌跡</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Future color:</source>
        <translation>未來軌跡顏色：</translation>
    </message>
    <message>
        <location line="+0"/>
        <source>Show/hide the path after the current time</source>
        <translation>顯示或隱藏目前時間之後的軌跡</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::UrdfParser</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/urdf_parser.cpp" line="+105"/>
        <source>URDF mesh reference exceeds the browser string limit</source>
        <translation>URDF 網格參照超過瀏覽器字串長度限制</translation>
    </message>
    <message>
        <location line="+52"/>
        <source>URDF material reference exceeds the browser string limit</source>
        <translation>URDF 材質參照超過瀏覽器字串長度限制</translation>
    </message>
    <message>
        <location line="+118"/>
        <source>robot_description too large (%1 MiB, limit 32 MiB)</source>
        <translation>robot_description 過大（%1 MiB，上限為 32 MiB）</translation>
    </message>
    <message>
        <location line="+11"/>
        <location line="+11"/>
        <source>Parse error: %1</source>
        <translation>解析錯誤：%1</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Parse error: empty document</source>
        <translation>解析錯誤：文件為空</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Format &apos;%1&apos; is not supported — only URDF</source>
        <translation>不支援格式「%1」，僅支援 URDF</translation>
    </message>
    <message>
        <location line="-113"/>
        <location line="+127"/>
        <source>URDF exceeds the browser material limit</source>
        <translation>URDF 超過瀏覽器材質數量限制</translation>
    </message>
    <message>
        <location line="-132"/>
        <location line="+140"/>
        <source>URDF material name exceeds the browser string limit</source>
        <translation>URDF 材質名稱超過瀏覽器字串長度限制</translation>
    </message>
    <message>
        <location line="-86"/>
        <source>Unsupported format: xacro (%1). Only a fully expanded URDF can be loaded: run `xacro robot.urdf.xacro name:=value &gt; robot.urdf` with the arguments your launch file passes. A recorded /robot_description normally holds the expanded robot.</source>
        <translation>不支援的格式：xacro（%1）。僅能載入完全展開的 URDF：請使用啟動檔傳入的參數執行 `xacro robot.urdf.xacro name:=value &gt; robot.urdf`。錄製的 /robot_description 通常包含已展開的機器人模型。</translation>
    </message>
    <message>
        <location line="+18"/>
        <source>the file name ends in .xacro</source>
        <translation>檔名以 .xacro 結尾</translation>
    </message>
    <message>
        <location line="+41"/>
        <source>found &lt;%1&gt;</source>
        <translation>發現 &lt;%1&gt;</translation>
    </message>
    <message>
        <location line="+46"/>
        <source>URDF exceeds the browser link limit</source>
        <translation>URDF 超過瀏覽器連桿數量限制</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>URDF link name exceeds the browser string limit</source>
        <translation>URDF 連桿名稱超過瀏覽器字串長度限制</translation>
    </message>
    <message>
        <location line="+13"/>
        <location line="+21"/>
        <source>URDF exceeds the browser geometry limit</source>
        <translation>URDF 超過瀏覽器幾何體數量限制</translation>
    </message>
    <message>
        <location line="+27"/>
        <source>URDF exceeds the browser joint limit</source>
        <translation>URDF 超過瀏覽器關節數量限制</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>URDF joint field exceeds the browser string limit</source>
        <translation>URDF 關節欄位超過瀏覽器字串長度限制</translation>
    </message>
    <message>
        <location line="+17"/>
        <source>Parse error: &lt;robot&gt; has no &lt;link&gt; elements</source>
        <translation>解析錯誤：&lt;robot&gt; 中沒有 &lt;link&gt; 元素</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::UrlFetcher</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/url_fetcher.cpp" line="+99"/>
        <source>network share refused: %1</source>
        <translation>已拒絕網路共用：%1</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>unsupported URL scheme &apos;%1&apos;</source>
        <translation>不支援的 URL 通訊協定「%1」</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>remote fetch is disabled</source>
        <translation>遠端擷取已停用</translation>
    </message>
</context>
<context>
    <name>pj::scene3d::VoxelGridLayer</name>
    <message>
        <location filename="../../pj_scene3D/widgets/src/layers/voxel_grid_layer.cpp" line="+312"/>
        <source>Voxel-grid payload is %1 MiB; the limit is %2 MiB</source>
        <translation>體素網格的資料大小為 %1 MiB；上限為 %2 MiB</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Voxel grid could not be decoded: %1</source>
        <translation>無法解碼體素網格：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>This layer accepts VoxelGrid samples only</source>
        <translation>此圖層僅接受 VoxelGrid 樣本</translation>
    </message>
    <message>
        <location line="+13"/>
        <source>Voxel grid too large to display: %1 voxels (corrupt or unsupported dimensions)</source>
        <translation>體素網格過大，無法顯示：%1 個體素（維度資料已損壞或不支援）</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Voxel grid is %1 x %2 x %3 (%4 voxels); the layer limit is %5</source>
        <translation>體素網格大小為 %1 x %2 x %3（%4 個體素）；單圖層的上限為 %5 個體素</translation>
    </message>
    <message>
        <location line="+7"/>
        <source>Voxel grid has an invalid cell size or origin pose</source>
        <translation>體素網格的格子尺寸或原點位姿無效</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Voxel grid has no displayable fields</source>
        <translation>體素網格沒有可顯示的欄位</translation>
    </message>
    <message>
        <location line="+12"/>
        <source>Not enough memory to pack this voxel grid</source>
        <translation>記憶體不足，無法封裝此體素網格</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Voxel-grid packing failed: %1</source>
        <translation>體素網格封裝失敗：%1</translation>
    </message>
    <message>
        <location line="+4"/>
        <source>Voxel grid field layout could not be packed</source>
        <translation>無法封裝體素網格的欄位排列</translation>
    </message>
    <message>
        <location line="+92"/>
        <source>Layer needs %1 voxels; only %2 remain in this view&apos;s budget</source>
        <translation>圖層需要 %1 個體素；此檢視的剩餘配額僅為 %2 個</translation>
    </message>
    <message>
        <location line="+105"/>
        <source>Field:</source>
        <translation>欄位：</translation>
    </message>
    <message>
        <location line="+10"/>
        <source>Colors:</source>
        <translation>配色：</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>All cells</source>
        <translation>所有格子</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Non-zero</source>
        <translation>非零值</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>Threshold</source>
        <translation>閾值</translation>
    </message>
    <message>
        <location line="+1"/>
        <source>In range</source>
        <translation>範圍內</translation>
    </message>
    <message>
        <location line="+2"/>
        <source>Draw:</source>
        <translation>繪製：</translation>
    </message>
    <message>
        <location line="+9"/>
        <source>Threshold:</source>
        <translation>閾值：</translation>
    </message>
    <message>
        <location line="+3"/>
        <source>Auto colormap range</source>
        <translation>自動調整色彩對映範圍</translation>
    </message>
    <message>
        <location line="+8"/>
        <source>Range min:</source>
        <translation>範圍下限：</translation>
    </message>
    <message>
        <location line="+6"/>
        <source>Range max:</source>
        <translation>範圍上限：</translation>
    </message>
    <message>
        <location line="+33"/>
        <source>Opacity:</source>
        <translation>不透明度：</translation>
    </message>
</context>
</TS>
