# 频谱分析仪

`SaControlDialog` 创建设置控件、频谱图和瀑布图。`SaControls` 保存配置。音频从 LMMS 传到界面，依次经过三个线程。

1. 混音线程调用 `Analyzer::processAudioBuffer()`，把采样写入无锁环形缓冲区。避免等待互斥锁或执行耗时不可预测的操作，以免音频中断。
2. 分析线程在 `SaProcessor::analyze()` 中读取采样，执行快速傅里叶变换（FFT），准备绘图数据。减少锁竞争可以提高处理速度。
3. 界面线程在 `SaSpectrumView` 和 `SaWaterfallView` 的 `paintEvent()` 中绘图。各控件的绘制时间会累加，计算量大的工作应放在分析线程。
