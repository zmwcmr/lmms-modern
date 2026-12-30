# 矢量示波器

左右声道的采样值分别决定图中每个点的两个坐标。旧点逐渐淡出，新点持续加入，显示最近一段音频的立体声分布。

`VecControlDialog` 显示旋钮和绘图区，`VecControls` 保存参数模型和设置。`Vectorscope` 从 LMMS 获取采样，经无锁环形缓冲区交给 `VectorView` 计算和绘制，避免音频线程等待界面刷新。
