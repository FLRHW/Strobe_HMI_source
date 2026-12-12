################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/ILI9341_driver.c \
../Core/Src/fonts.c \
../Core/Src/hmi.c \
../Core/Src/hmi_touch_cal.c \
../Core/Src/hmi_touch.c \
../Core/Src/hmi_screen.c \
../Core/Src/hmi_uart.c \
../Core/Src/hmi_encoder.c \
../Core/Src/main.c \
../Core/Src/stm32g4xx_hal_msp.c \
../Core/Src/stm32g4xx_it.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32g4xx.c 

OBJS += \
./Core/Src/ILI9341_driver.o \
./Core/Src/fonts.o \
./Core/Src/hmi.o \
./Core/Src/hmi_touch_cal.o \
./Core/Src/hmi_touch.o \
./Core/Src/hmi_screen.o \
./Core/Src/hmi_uart.o \
./Core/Src/hmi_encoder.o \
./Core/Src/main.o \
./Core/Src/stm32g4xx_hal_msp.o \
./Core/Src/stm32g4xx_it.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32g4xx.o 

C_DEPS += \
./Core/Src/ILI9341_driver.d \
./Core/Src/fonts.d \
./Core/Src/hmi.d \
./Core/Src/hmi_touch_cal.d \
./Core/Src/hmi_touch.d \
./Core/Src/hmi_screen.d \
./Core/Src/hmi_uart.d \
./Core/Src/hmi_encoder.d \
./Core/Src/main.d \
./Core/Src/stm32g4xx_hal_msp.d \
./Core/Src/stm32g4xx_it.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32g4xx.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DSTM32G431xx -DUSE_FULL_LL_DRIVER -DUSE_HAL_DRIVER -c -I../Core/Inc -I../Drivers/STM32G4xx_HAL_Driver/Inc -I../Drivers/CMSIS/Device/ST/STM32G4xx/Include -I../Drivers/CMSIS/Include -I../Drivers/STM32G4xx_HAL_Driver/Inc/Legacy -I../USB_Device/App -I../USB_Device/Target -I../Middlewares/ST/STM32_USB_Device_Library/Core/Inc -I../Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/ILI9341_driver.cyclo ./Core/Src/ILI9341_driver.d ./Core/Src/ILI9341_driver.o ./Core/Src/ILI9341_driver.su ./Core/Src/fonts.cyclo ./Core/Src/fonts.d ./Core/Src/fonts.o ./Core/Src/fonts.su ./Core/Src/hmi.cyclo ./Core/Src/hmi.d ./Core/Src/hmi.o ./Core/Src/hmi.su ./Core/Src/hmi_touch_cal.cyclo ./Core/Src/hmi_touch_cal.d ./Core/Src/hmi_touch_cal.o ./Core/Src/hmi_touch_cal.su ./Core/Src/hmi_touch.cyclo ./Core/Src/hmi_touch.d ./Core/Src/hmi_touch.o ./Core/Src/hmi_touch.su ./Core/Src/hmi_screen.cyclo ./Core/Src/hmi_screen.d ./Core/Src/hmi_screen.o ./Core/Src/hmi_screen.su ./Core/Src/hmi_uart.cyclo ./Core/Src/hmi_uart.d ./Core/Src/hmi_uart.o ./Core/Src/hmi_uart.su ./Core/Src/hmi_encoder.cyclo ./Core/Src/hmi_encoder.d ./Core/Src/hmi_encoder.o ./Core/Src/hmi_encoder.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/stm32g4xx_hal_msp.cyclo ./Core/Src/stm32g4xx_hal_msp.d ./Core/Src/stm32g4xx_hal_msp.o ./Core/Src/stm32g4xx_hal_msp.su ./Core/Src/stm32g4xx_it.cyclo ./Core/Src/stm32g4xx_it.d ./Core/Src/stm32g4xx_it.o ./Core/Src/stm32g4xx_it.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32g4xx.cyclo ./Core/Src/system_stm32g4xx.d ./Core/Src/system_stm32g4xx.o ./Core/Src/system_stm32g4xx.su

.PHONY: clean-Core-2f-Src

