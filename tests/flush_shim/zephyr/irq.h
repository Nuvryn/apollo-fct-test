void test_connect(void (*handler)(const void *), const void *arg);
#define IRQ_CONNECT(irq, priority, handler, arg, flags) test_connect(handler, arg)
void irq_enable(unsigned int irq);
void irq_disable(unsigned int irq);
