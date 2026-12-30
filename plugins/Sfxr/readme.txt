Sfxr 音效生成器
================

原作 DrPetter（2007 年，LD48 第 10 届），Wong Cho Ching 移植到 LMMS。
原作说明见 http://www.drpetter.se/project_sfxr.html 。

先按类别生成音效，再调节参数。Randomize 随机生成新音色，Mutate 对当前音色做小幅调整。提高音量时注意削波。

- 包络决定起音、持续和衰减时间。Sustain Punch 增强持续段开头的冲击感。
- 起始频率决定基础音高。向下滑音越过最低频率时停止发声。Slide 控制滑音速度，Delta Slide 控制速度的变化。颤音深度和速率决定音高摆动的幅度与快慢。
- 音高跳变的 Amount 决定变化量，Speed 决定跳变前的等待时间。
- 方波占空比决定正半周所占的比例，可随时间变化。重复速率非零时会定期重置频率和占空比，包络和滤波器继续运行。
- 移相效果将延迟后的信号叠加到原声上。最后用带共振的低通滤波器调整明亮度，用高通滤波器削弱低频杂音。

以下 MIT 许可原文须保留。

Copyright (c) 2007 Tomas Pettersson

Permission is hereby granted, free of charge, to any person
obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use,
copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following
conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
OTHER DEALINGS IN THE SOFTWARE.



----------------------

http://www.drpetter.se

  drpetter@gmail.com

----------------------

