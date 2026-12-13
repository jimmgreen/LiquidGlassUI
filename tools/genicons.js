const I=require('@hugeicons/core-free-icons');
const fs=require('fs');
const names='AlarmClockIcon ArchiveIcon ArrowDown02Icon ArrowLeft02Icon ArrowRight02Icon ArrowUp02Icon BellOffIcon Cancel01Icon CheckIcon ChevronDownIcon Clock01Icon CloudIcon CopyIcon CropIcon Cursor01Icon Delete02Icon Download01Icon EllipsisIcon FileEditIcon Flag02Icon FlameIcon Folder01Icon FolderInputIcon GitBranchIcon HeadphonesIcon HeartIcon Home01Icon Layers01Icon LayoutGridIcon LibraryIcon Link02Icon ListIcon LocateFixedIcon Mail01Icon MailOpenIcon Mic01Icon MinusIcon MoonIcon NavigationIcon Notification01Icon PencilIcon PlayIcon PlusIcon RotateCcwIcon Rows3Icon Search01Icon Share08Icon ShoppingBag01Icon SlidersHorizontalIcon SmartWatch01Icon SmartphoneIcon SunriseIcon Tag01Icon TextIcon TypeIcon UsersIcon ZapIcon'.split(' ');
// LumenPDF（PDF 阅读 / 批注 / 页面 / 合并）用到的图标：同一套 Hugeicons、同一描边 1.5，宿主不再自绘图标。
// 已在上面列表里的（Home01、Folder01、Search01、Cancel01、Delete02、Copy、Plus、Minus、Check、Text、Pencil、
// Ellipsis、ChevronDown、Clock01、Download01、LayoutGrid…）直接复用，不重复收录。
names.push(...'BookOpen01Icon BookOpen02Icon PenTool02Icon Files01Icon CombineIcon HandGripIcon ZoomInAreaIcon ZoomInIcon ZoomOutIcon StickyNote02Icon HighlighterIcon UnderlineIcon StrikethroughIcon SquareIcon CircleIcon ArrowUpRight01Icon LineIcon Image01Icon Stamp01Icon SignatureIcon ColorPickerIcon SidebarLeftIcon Undo02Icon Redo02Icon PrinterIcon FloppyDiskIcon FitToScreenIcon ArrowHorizontalIcon File01Icon PaintBoardIcon Layout2ColumnIcon Layout2RowIcon RotateClockwiseIcon FileAddIcon FileImportIcon FileExportIcon FileZipIcon Scissor01Icon DropletIcon Bookmark02Icon LockPasswordIcon ImageDownloadIcon NotepadTextIcon InformationCircleIcon VolumeHighIcon ComputerSettingsIcon Settings02Icon WindowsNewIcon SquareArrowExpand01Icon Square01Icon ChevronUpIcon ChevronLeftIcon ChevronRightIcon PinIcon ClipboardPasteIcon CloudUploadIcon SecurityCheckIcon Loading03Icon FilterHorizontalIcon DragDropVerticalIcon EyeIcon ViewOffIcon MessageEdit01Icon Sorting01Icon Pdf02Icon Doc02Icon Xls02Icon Ppt02Icon Txt02Icon Alert02Icon SquareLock02Icon SquareUnlock02Icon Sun03Icon SquareArrowShrink01Icon Menu01Icon PauseIcon ArrowReloadHorizontalIcon CheckmarkSquare02Icon HelpCircleIcon Calendar03Icon KeyboardIcon Logout01Icon TextBoldIcon TextItalicIcon TextAlignLeftIcon TextAlignCenterIcon TextAlignRightIcon ArrowVerticalIcon TextFontIcon'.split(' '));
// Pulse（文件管理器）侧栏 / 工具栏 / 右键菜单用到的图标：同一套 Hugeicons、同一描边 1.5，颜色与玻璃交给控件
// （IconView Glyph / Tile、按钮透镜）。已有的 Folder01、Image01、Headphones、Tag01、Copy、Scissor01、
// ClipboardPaste、Delete02、Search01 直接复用。对应：桌面 Computer、此电脑 Laptop、驱动器 HardDrive、
// 下载 SquareArrowDown02、文档 File02、视频 Video01、收藏 Star、最近 History、回收站 RestoreBin、网络 Globe02、
// 视觉搜索 CenterFocus、重命名 CursorText、应用 DashboardSquareAdd、工作区 Layout01、
// 右侧面板 SidebarRight / SidebarRight01（收起）、新建 AddCircle。
names.push(...'ComputerIcon LaptopIcon HardDriveIcon SquareArrowDown02Icon File02Icon Video01Icon StarIcon HistoryIcon RestoreBinIcon Globe02Icon CenterFocusIcon CursorTextIcon DashboardSquareAddIcon Layout01Icon SidebarRightIcon SidebarRight01Icon AddCircleIcon'.split(' '));
// 各段在网站上是独立 <path>，首个相对 m 从 (0,0) 起算；拼接后须改成绝对 M。
const NUM='[-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?';
const abs=d=>d.trim().replace(new RegExp('^m[\\s,]*('+NUM+')[\\s,]*('+NUM+')([\\s,]*)(?=[-+.\\d])?'),(m0,x,y,sp)=>{
  const rest=d.trim().slice(m0.length); return 'M'+x+' '+y+(/^[\s,]*[-+.\d]/.test(rest)?'l':'');});
const circ=(cx,cy,r)=>`M${cx-r} ${cy}A${r} ${r} 0 1 0 ${+cx+ +r} ${cy}A${r} ${r} 0 1 0 ${cx-r} ${cy}Z`;
const out=[];
for(const n of [...new Set(names)]){ const v=I[n]; if(!v) throw new Error('缺图标 '+n); const parts=[];
  for(const [k,a] of v){ if(k==='path') parts.push(abs(a.d)); else if(k==='circle') parts.push(circ(+a.cx,+a.cy,+a.r)); }
  out.push([n.replace(/Icon$/,''), parts.join(' '), 1.5]); }
// Kit 自带 Icon.tsx（strokeWidth 2）
const kit={sun:{circles:[[12,12,4]],paths:['M12 2.5v2M12 19.5v2M4.6 4.6l1.4 1.4M18 18l1.4 1.4M2.5 12h2M19.5 12h2M4.6 19.4 6 18M18 6l1.4-1.4']},
moon:{paths:['M20.5 14.2A8.5 8.5 0 0 1 9.8 3.5a8.5 8.5 0 1 0 10.7 10.7Z']},plus:{paths:['M12 5v14M5 12h14']},minus:{paths:['M5 12h14']},
check:{paths:['m5 12.5 4.5 4.5L19 7.5']},close:{paths:['M6 6l12 12M18 6 6 18']},search:{circles:[[11,11,6.5]],paths:['m16 16 4.5 4.5']},
'arrow-right':{paths:['M4.5 12h15M13.5 6l6 6-6 6']},'chevron-down':{paths:['m6 9 6 6 6-6']},
settings:{circles:[[12,12,3]],paths:['M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06A1.65 1.65 0 0 0 4.6 15a1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06A1.65 1.65 0 0 0 9 4.6a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06A1.65 1.65 0 0 0 19.4 9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1Z']},
bell:{paths:['M18 8.5a6 6 0 1 0-12 0c0 7-3 8.5-3 8.5h18s-3-1.5-3-8.5Z','M13.7 20.5a2 2 0 0 1-3.4 0']},
volume:{paths:['M11 5 6 9H2.5v6H6l5 4V5Z','M15.5 8.5a5 5 0 0 1 0 7M18.5 5.5a9 9 0 0 1 0 13']},
sparkle:{paths:['M12 3c.6 4.6 2.4 6.4 7 7-4.6.6-6.4 2.4-7 7-.6-4.6-2.4-6.4-7-7 4.6-.6 6.4-2.4 7-7Z']}};
const camel=s=>s.split('-').map(w=>w[0].toUpperCase()+w.slice(1)).join('');
for(const k in kit){ const s=kit[k]; const parts=[...(s.circles||[]).map(c=>circ(...c)), ...s.paths.map(abs)]; out.push(['Kit'+camel(k), parts.join(' '), 2]); }
// 组件内部用的加粗变体（手风琴上 / 下 / 关闭钮 stroke 2.5；输入框清除叉 glass-input.tsx Cross stroke 2.25）
out.push(['KitChevronUp','M18 15l-6-6-6 6',2.5],['KitChevronDownBold','M6 9l6 6 6-6',2.5],['KitCloseBold','M18 6 6 18M6 6l12 12',2.5],['KitCross','M7 7l10 10M17 7 7 17',2.25]);
// 手型工具（平移）：库自己画的张开手掌，四指高低错落、拇指外展，描边 1.5 与 Hugeicons 一致（HandGrip 是握力器，不是手）。
out.push(['Hand','M7.2 14.6V7A1.55 1.55 0 0 1 10.3 7V11.6 M10.3 7V4.3A1.55 1.55 0 0 1 13.4 4.3V11.4 M13.4 5.6A1.55 1.55 0 0 1 16.5 5.6V11.6 M16.5 8.6A1.55 1.55 0 0 1 19.6 8.6V14.2C19.6 18.3 16.4 21.6 12.3 21.6H11.6C9.7 21.6 8 20.8 6.7 19.4L3.7 15.9A1.65 1.65 0 0 1 6.2 13.7L7.2 14.6',1.5]);
let h=`// lg/Icons.h —— 图标：Hugeicons（core-free-icons 4.4.0，MIT，24×24 描边 1.5）——网站演示用的一组 + LumenPDF 用的一组，\n// 以及组件库自带的 Icon.tsx（Kit*，描边 2）。由 tools/genicons.js 生成，勿手改。绘制：lg::DrawIcon（Draw.h）。\n#pragma once\n#include <cstdint>\n\nnamespace lg {\n\nenum class Icon : uint16_t {\n    None,\n`;
for(const [n] of out) h+=`    ${n},\n`;
h+=`    Count\n};\n\n} // namespace lg\n`;
fs.writeFileSync('/home/user/LiquidGlassUI/include/lg/Icons.h',h);
let c=`// icons_data.inc —— 由 tools/genicons.js 生成（Hugeicons core-free-icons 4.4.0，MIT）。\n// { SVG 路径（24×24 视口）, 默认描边宽 }，顺序与 lg::Icon 一致（下标 0 = None）。\n{nullptr, 0.0f},\n`;
for(const [n,d,w] of out) c+=`{"${d.replace(/"/g,'')}", ${w===2.25?'2.25':w.toFixed(1)}f},  // ${n}\n`;
fs.writeFileSync('/home/user/LiquidGlassUI/src/engine/icons_data.inc',c);
console.log(out.length);
