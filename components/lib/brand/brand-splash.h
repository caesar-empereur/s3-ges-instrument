#ifndef BRAND_SPLASH_H
#define BRAND_SPLASH_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 品牌启动画面（泰莎光电 / TAISHA OPTO）。
 * 阻塞播放：椭圆和文字先淡入，然后脉冲信号从左到右画出，停留片刻后返回。
 * 调用方随后加载下一个界面，再调用 brand_splash_delete() 释放本界面。
 */
void brand_splash_show(void);
void brand_splash_delete(void);

#ifdef __cplusplus
}
#endif

#endif
