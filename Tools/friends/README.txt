PLANTER
Windows 试玩版 / Windows test build

(English below)


================================================================
中文
================================================================

怎么启动
--------
1. 先把整个压缩包解压出来，不要在压缩包里直接双击。
   解压到路径短一点的地方（比如 D:\Games），里面有些文件的路径很长。
2. 双击 Planter.exe。
3. 第一次运行，Windows 可能弹出蓝色的“Windows 已保护你的电脑”。
   这是因为游戏没有买代码签名。点“更多信息”，再点“仍要运行”。
4. 出现的是手腕上那台终端的菜单。默认是英文，
   选 LANGUAGE 那一行点一下可以换成中文。

如果启动不了
------------
- 提示缺少 VCRUNTIME140.dll 或 MSVCP140.dll：
  运行一次 Engine\Extras\Redist\en-us\vc_redist.x64.exe（微软的运行库），再启动。
- 被直接拦下、没有“仍要运行”的选项，或者弹出一个写着
  “Couldn't start ... CreateProcess() returned 11c7” 的错误框：
  你的电脑开着 Smart App Control（智能应用控制），它不放行没有签名的程序。
  可以试一次：右键压缩包 → 属性 → 勾上“解除锁定” → 确定，然后重新解压再运行。
  还不行的话，这台电脑目前玩不了这个版本，请告诉把游戏发给你的人。
- 启动后一直是林子的画面、没有菜单：同样请告诉发给你的人。

需要什么样的电脑
----------------
64 位的 Windows 10 或 11，支持 DirectX 12 的独立显卡。
这个版本只在一台高端显卡的机器上跑过。
卡的话：菜单 SETTINGS → PICTURE，把 QUALITY 和 RENDER 调低。

按键
----
走                 W A S D
转向               鼠标
抬起终端           按住鼠标右键
转终端上的旋钮     滚轮，或 Q / E
菜单：上下         W / S 或滚轮
菜单：调数值       A / D
确认、翻页         鼠标左键、空格或回车
菜单、返回上一页   Tab 或 Esc
结束后再来一局     R
退出               菜单里的 LEAVE

用 Xbox 手柄也可以（插上就能用，随时可以和键鼠换着用）：
走                 左摇杆（推得轻走得慢）
转向、抬头低头     右摇杆
抬起终端           按住左扳机（LT）
转终端上的旋钮     LB / RB；十字键左右是一格一格地转
菜单：移动、调数值 十字键或左摇杆
确认、翻页         A
返回上一页         B
菜单               菜单键（三条横线的那个）
结束后再来一局     Y
摇杆的快慢、上下反转、震动开关在 SETTINGS → CONTROLS。
PlayStation 手柄在 Windows 上通常要经过 Steam 才认得出来。

开头几页字会告诉你其余需要知道的事。

画面和声音
----------
- 这是一个恐怖氛围的作品。镜头会晃，画面有时会弯曲，偶尔有闪光。
  容易晕的话：SETTINGS → CAMERA，把 SHAKE 调低。
- 建议戴耳机。音量在 SETTINGS → SOUND。

她说的话（可选）
----------------
什么都不设置也能玩：林子里的她会说一些事先写好的句子。

如果你有自己的大模型 API 密钥，可以让她用真正的模型说话：
1. SETTINGS → HER VOICE。
2. SERVICE 选你的服务（DeepSeek、OpenAI、Claude、Gemini、OpenRouter、通义、
   Kimi、智谱、本地模型，或者自定义地址）。
3. 在游戏外把密钥复制到剪贴板，回到游戏，在 KEY 那一行点一下。
   屏幕上只显示末四位。
4. MODEL 那一行选一个模型。
5. 点 ASK IT SOMETHING 试一下。

需要知道的：
- 接上模型以后，游戏会把你这一局的大致情况（走了多久、停没停、她说过什么）
  发给你选的那家服务，用的是你的密钥、花的是你的额度。每一局是几十次很短的请求。
- 密钥以明文存在这台电脑的 %LOCALAPPDATA%\Planter\Saved\Model.json 里。
  想删掉：HER VOICE → FORGET THE KEY。
- 游戏会在后台开一个自带的小程序（node.exe），它只和这台电脑上的游戏本身通信，
  游戏退出时它也退出。

删除
----
删掉解压出来的文件夹。设置存在 %LOCALAPPDATA%\Planter，想清干净就把它也删掉。


================================================================
ENGLISH
================================================================

Starting it
-----------
1. Extract the whole zip first. Do not run it from inside the zip.
   Extract it somewhere with a short path (D:\Games, say): some files inside have long paths.
2. Double-click Planter.exe.
3. The first time, Windows may show a blue "Windows protected your PC" box.
   That is because the game has no code-signing certificate.
   Click "More info", then "Run anyway".
4. What you see is the menu on the device strapped to your wrist.

If it does not start
--------------------
- It says VCRUNTIME140.dll or MSVCP140.dll is missing:
  run Engine\Extras\Redist\en-us\vc_redist.x64.exe once (Microsoft's runtime), then start again.
- It is blocked with no "Run anyway" to click, or an error box says
  "Couldn't start ... CreateProcess() returned 11c7":
  Smart App Control is on on your PC, and it does not let unsigned programs run.
  One thing to try: right-click the zip > Properties > tick "Unblock" > OK,
  then extract it again and run it.
  If that does not help, this PC cannot run this build for now. Tell whoever sent you the game.
- It starts but only shows the wood, with no menu: tell whoever sent you the game.

What it needs
-------------
64-bit Windows 10 or 11 and a dedicated graphics card that supports DirectX 12.
This build has only ever been run on one high-end machine.
If it is slow: SETTINGS > PICTURE, turn QUALITY and RENDER down.

Keys
----
Walk                    W A S D
Look                    mouse
Raise the device        hold the right mouse button
Turn its dial           mouse wheel, or Q / E
Menu: up and down       W / S, or the wheel
Menu: change a value    A / D
Confirm, next page      left click, Space or Enter
Menu, back one page     Tab or Esc
Another walk at the end R
Quit                    LEAVE in the menu

An Xbox controller works too (plug it in; you can change between it and the keys at any time):
Walk                    left stick (a light push walks slowly)
Look                    right stick
Raise the device        hold the left trigger (LT)
Turn its dial           LB / RB; the D-pad, left and right, one notch at a time
Menu: move, change      the D-pad or the left stick
Confirm, next page      A
Back one page           B
Menu                    the menu button
Another walk at the end Y
Stick speed, flipping up and down, and vibration are under SETTINGS > CONTROLS.
A PlayStation controller on Windows usually has to go through Steam to be seen.

The first pages on the device tell you the rest.

Picture and sound
-----------------
- This is a horror piece. The camera sways, the picture sometimes bends,
  and now and then there is a flash of light.
  If it makes you queasy: SETTINGS > CAMERA, turn SHAKE down.
- Headphones are a good idea. Volumes are under SETTINGS > SOUND.

Her voice (optional)
--------------------
You can play without setting anything up: she speaks from lines written in advance.

If you have an API key for a language model of your own, she can speak through it:
1. SETTINGS > HER VOICE.
2. SERVICE: pick yours (DeepSeek, OpenAI, Claude, Gemini, OpenRouter, Qwen,
   Kimi, Zhipu, a local model, or an address of your own).
3. Copy your key outside the game, come back, and click the KEY line.
   Only its last four characters are shown.
4. MODEL: pick one from the list.
5. ASK IT SOMETHING to try it.

Good to know:
- Once a model is connected, the game sends a rough account of your walk
  (how long, whether you stopped, what she has said) to the service you chose,
  with your key and on your bill. A walk is a few dozen very short requests.
- The key is kept as plain text on this PC, in %LOCALAPPDATA%\Planter\Saved\Model.json.
  To remove it: HER VOICE > FORGET THE KEY.
- The game starts a small helper of its own in the background (node.exe).
  It only talks to the game on this computer, and it closes when the game closes.

Removing it
-----------
Delete the extracted folder. Settings are kept in %LOCALAPPDATA%\Planter;
delete that too if you want nothing left.
