/* SPDX-License-Identifier: MIT; Copyright (c) 2026 MJD */
#pragma once
void sim_spi_cs(int high);
void sim_spi_clock(int high);
void sim_spi_mosi(int high);
int sim_spi_miso(void);
void sim_spi_delay(unsigned microseconds);
void sim_spi_init_port(void);
