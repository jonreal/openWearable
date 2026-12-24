/* Copyright 2017 Jonathan Realmuto

 Licensed under the Apache License, Version 2.0 (the "License");
 you may not use this file except in compliance with the License.
 You may obtain a copy of the License at

     http://www.apache.org/licenses/LICENSE-2.0

 Unless required by applicable law or agreed to in writing, software
 distributed under the License is distributed on an "AS IS" BASIS,
 WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 See the License for the specific language governing permissions and
 limitations under the License.
=============================================================================*/

#include <stdlib.h>
#include <stdint.h>

#include "soc_AM33XX.h"
#include "hw_types.h"
#include "hw_hsi2c.h"
#include "hsi2c.h"
#include "i2cdriver.h"
#include "error.h"

extern volatile uint32_t* debug_buff;


static void I2cClearInterrupts(uint32_t regmap)
{
  /* I2C_IRQSTATUS: Clear all */
  HWREG(regmap + 0x28) = 0x7FFF;

  /* I2C_IRQENABLE_CLR: Clear all */
  HWREG(regmap + 0x30) = 0x7FFF;
}

static const uint32_t I2C_WAIT_BUDGET = 20000u;  // spin cap; fires only on a fault

// Bounded wait for an interrupt-status flag. Returns ERR_NONE, or a fault code
// on a peripheral error (NACK/AL/AERR/ROVR) or budget expiry.
static int I2cWaitFlag(uint32_t regmap, uint32_t flag)
{
  uint32_t n = 0;
  while (!(I2CMasterIntStatusEx(regmap, flag))) {
    if (I2CMasterErr(regmap))
      return ERR_I2C_NACK;
    if (++n > I2C_WAIT_BUDGET)
      return ERR_I2C_TIMEOUT;
  }
  return ERR_NONE;
}

// Bounded wait for the bus to go free.
static int I2cWaitBusFree(uint32_t regmap)
{
  uint32_t n = 0;
  while (I2CMasterBusBusy(regmap)) {
    if (++n > I2C_WAIT_BUDGET)
      return ERR_I2C_TIMEOUT;
  }
  return ERR_NONE;
}

// Record a fault on the handle and abort the transaction cleanly. The caller
// (a sensor or actuator class) decides what a failed transfer means: it reads
// i2c->last_err and raises the fail-stop when its own tolerance is used up.
static void I2cFault(i2c_t* i2c, int err)
{
  i2c->last_err = err;
  I2CMasterStop(i2c->regmap);
  I2cClearInterrupts(i2c->regmap);
}

i2c_t* I2cInit(uint8_t channel)
{
  i2c_t* i2c = malloc(sizeof(i2c_t));
  i2c->last_err = 0;

  /* J721E MAIN I2C: base = 0x02000000 + channel*0x10000 (channel N -> I2C N,
   * e.g. channel 2 -> I2C2 @ 0x02020000, header P9.19/P9.20). Unlike AM335x we
   * do NOT poke CM_PER here: on J721E the I2C functional clock is provisioned
   * outside the firmware (Linux/DM keeps the controller clocked). Same base-swap
   * pattern as spidriver.c -> mcspi_j721e.c; the OMAP I2C register offsets used
   * by hsi2c.c are identical between AM335x and J721E. */
  i2c->regmap = 0x02000000u + (uint32_t)channel * 0x10000u;

  /* I2C_SYS : soft reset */
  HWREG(i2c->regmap + 0x10) = (1 << 1);
  __delay_cycles(1000);

  /* Reset/disable i2c */
  I2CMasterDisable(i2c->regmap);

  /* Disable auotidle */
  I2CAutoIdleDisable(i2c->regmap);

  /* Bus speed 400 kHz */
  I2CMasterInitExpClk(i2c->regmap, 48000000, 12000000, 400000);
  __delay_cycles(1000);

  /* Enable */
  I2CMasterEnable(i2c->regmap);
  __delay_cycles(5000);

  return i2c;
}

void I2cCleanUp(i2c_t* i2c)
{
  I2cClearInterrupts(i2c->regmap);

  /* I2C_CON : reset */
  HWREG(i2c->regmap + 0xA4) = 0x0;

  /* I2C_SYS : solft reset */
  HWREG(i2c->regmap + 0x10) = (1 << 1);

  free(i2c);
}

uint8_t I2cRxByte(i2c_t* i2c, uint8_t addr, uint8_t reg)
{
  int err;

  i2c->last_err = 0;
  uint8_t rtn = 0;

  I2cClearInterrupts(i2c->regmap);

  /* Slave address */
  I2CMasterSlaveAddrSet(i2c->regmap, addr);

  /* Tx 1 byte first - devReg */
  I2CSetDataCount(i2c->regmap, 0x1);

  /* Configure as master transmitter */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_TX);

  /* Enable transmit, recieve and registers ready interrupt */
  I2CMasterIntEnableEx(i2c->regmap, I2C_INT_TRANSMIT_READY
                                  | I2C_INT_RECV_READY
                                  | I2C_INT_ADRR_READY_ACESS);

  /* Make sure bus is free */
  if ((err = I2cWaitBusFree(i2c->regmap))) { I2cFault(i2c, err); return 0; }

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  /* Wait for transmit ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_TRANSMIT_READY))) { I2cFault(i2c, err); return 0; }

  /* Write devive register (devReg) to fifo */
  I2CMasterDataPut(i2c->regmap, reg);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_TRANSMIT_READY);

  /* Wait for registers ready int */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return 0; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Rx 1 byte (response) */
  I2CSetDataCount(i2c->regmap, 0x1);

  /* Configure as master reciever */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_RX);

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  /* Wait for receive ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_RECV_READY))) { I2cFault(i2c, err); return 0; }

  /* Get data from fifo */
  rtn = I2CMasterDataGet(i2c->regmap);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_RECV_READY);

  /* Stop condition */
  I2CMasterStop(i2c->regmap);

  I2cClearInterrupts(i2c->regmap);

  return rtn;
}

void I2cRxBurst(i2c_t* i2c,
                  uint8_t addr, uint8_t reg, uint16_t len, uint8_t *buffer)
{
  int err;

  i2c->last_err = 0;
  uint16_t i = 0;

  I2cClearInterrupts(i2c->regmap);

  /* Slave address */
  I2CMasterSlaveAddrSet(i2c->regmap, addr);

  /* Configure as master transmitter */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_TX);

  /* Tx 1 byte first - devReg */
  I2CSetDataCount(i2c->regmap, 0x1);

  /* Enable transmit, recieve and registers ready interrupt */
  I2CMasterIntEnableEx(i2c->regmap, I2C_INT_TRANSMIT_READY
                                  | I2C_INT_RECV_READY
                                  | I2C_INT_ADRR_READY_ACESS);

  /* Make sure bus is free */
  if ((err = I2cWaitBusFree(i2c->regmap))) { I2cFault(i2c, err); return; }

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  /* Wait for transmit ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_TRANSMIT_READY))) { I2cFault(i2c, err); return; }

  /* Write devive register (devReg) to fifo */
  I2CMasterDataPut(i2c->regmap, reg);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_TRANSMIT_READY);

  /* Wait for registers ready int */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Configure as master reciever */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_RX);

  /* Rx bytes (num of data bytes) */
  I2CSetDataCount(i2c->regmap, len);

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  while(I2CDataCountGet(i2c->regmap) != 0){

    /* Wait for receive ready */
    if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_RECV_READY))) { I2cFault(i2c, err); return; }

    buffer[i++] = I2CMasterDataGet(i2c->regmap);

    /* Clear int */
    I2CMasterIntClearEx(i2c->regmap, I2C_INT_RECV_READY);
  }

  /* Wait for registers ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Stop condition */
  I2CMasterStop(i2c->regmap);

  I2cClearInterrupts(i2c->regmap);
}



void I2cTxByte(i2c_t* i2c, uint8_t addr, uint8_t reg, uint8_t tx)
{
  int err;

  i2c->last_err = 0;
  I2cClearInterrupts(i2c->regmap);

  /* Slave address */
  I2CMasterSlaveAddrSet(i2c->regmap, addr);

  /* Tx: 2 bytes  devReg, Tx */
  I2CSetDataCount(i2c->regmap, 0x2);

  /* Configure as master transmitter */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_TX);

  /* Enable transmit, recieve and registers ready interrupt */
  I2CMasterIntEnableEx(i2c->regmap, I2C_INT_TRANSMIT_READY
                                  | I2C_INT_RECV_READY
                                  | I2C_INT_ADRR_READY_ACESS);

  /* Make sure bus is free */
  if ((err = I2cWaitBusFree(i2c->regmap))) { I2cFault(i2c, err); return; }

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  /* Wait for transmit ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_TRANSMIT_READY))) { I2cFault(i2c, err); return; }

  /* Write devive register (devReg) to fifo */
  I2CMasterDataPut(i2c->regmap, reg);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_TRANSMIT_READY);

  /* Wait for transmit ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_TRANSMIT_READY))) { I2cFault(i2c, err); return; }

  /* Write payload to fifo */
  I2CMasterDataPut(i2c->regmap, tx);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_TRANSMIT_READY);

  /* Wait for registers ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Stop condition */
  I2CMasterStop(i2c->regmap);

  I2cClearInterrupts(i2c->regmap);
}

void I2cTxByteNoReg(i2c_t* i2c, uint8_t addr, uint8_t tx)
{
  int err;

  i2c->last_err = 0;
  I2cClearInterrupts(i2c->regmap);

  /* Slave address */
  I2CMasterSlaveAddrSet(i2c->regmap, addr);

  /* Tx: 1 bytes tx */
  I2CSetDataCount(i2c->regmap, 0x1);

  /* Configure as master transmitter */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_TX);

  /* Enable transmit, recieve and registers ready interrupt */
  I2CMasterIntEnableEx(i2c->regmap, I2C_INT_TRANSMIT_READY
                                  | I2C_INT_RECV_READY
                                  | I2C_INT_ADRR_READY_ACESS);

  /* Make sure bus is free */
  if ((err = I2cWaitBusFree(i2c->regmap))) { I2cFault(i2c, err); return; }

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  /* Wait for transmit ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_TRANSMIT_READY))) { I2cFault(i2c, err); return; }

  /* Write payload (tx) to fifo */
  I2CMasterDataPut(i2c->regmap, tx);

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_TRANSMIT_READY);

  /* Wait for registers ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Stop condition */
  I2CMasterStop(i2c->regmap);

  I2cClearInterrupts(i2c->regmap);
}

void I2cRxBurstNoReg(i2c_t* i2c,
                uint8_t addr, uint16_t len, uint8_t *buffer)
{
  int err;

  i2c->last_err = 0;
  uint16_t i = 0;

  I2cClearInterrupts(i2c->regmap);

  /* Slave address */
  I2CMasterSlaveAddrSet(i2c->regmap, addr);

  /* Configure as master reciever */
  I2CMasterControl(i2c->regmap, I2C_CFG_MST_RX);

  /* Enable transmit, recieve and registers ready interrupt */
  I2CMasterIntEnableEx(i2c->regmap, I2C_INT_TRANSMIT_READY
                                  | I2C_INT_RECV_READY
                                  | I2C_INT_ADRR_READY_ACESS);

  /* Rx bytes (num of data bytes) */
  I2CSetDataCount(i2c->regmap, len);

  /* Start condition */
  I2CMasterStart(i2c->regmap);

  while(I2CDataCountGet(i2c->regmap) != 0){

    /* Wait for receive ready */
    if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_RECV_READY))) { I2cFault(i2c, err); return; }

    buffer[i++] = I2CMasterDataGet(i2c->regmap);

    /* Clear int */
    I2CMasterIntClearEx(i2c->regmap, I2C_INT_RECV_READY);
  }

  /* Wait for registers ready */
  if ((err = I2cWaitFlag(i2c->regmap, I2C_INT_ADRR_READY_ACESS))) { I2cFault(i2c, err); return; }

  /* Clear int */
  I2CMasterIntClearEx(i2c->regmap, I2C_INT_ADRR_READY_ACESS);

  /* Stop condition */
  I2CMasterStop(i2c->regmap);

  I2cClearInterrupts(i2c->regmap);
}
