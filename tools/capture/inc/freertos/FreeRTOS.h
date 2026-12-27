
#define configNUMBER_OF_CORES 2
#define strlcpy(d,s,n) snprintf(d,n,"%s",s)
typedef int TickType_t,BaseType_t;
#define pdMS_TO_TICKS(n) (n)
#define xTaskGetTickCount() millis()
