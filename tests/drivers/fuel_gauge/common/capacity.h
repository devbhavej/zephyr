/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TESTS_DRIVERS_FUEL_GAUGE_COMMON_CAPACITY_H_
#define TESTS_DRIVERS_FUEL_GAUGE_COMMON_CAPACITY_H_

#include <zephyr/drivers/emul.h>
#include <zephyr/drivers/fuel_gauge.h>
#include <zephyr/drivers/i2c_emul.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#define CAPACITY_MODE_REG    0x03U
#define CAPACITY_MODE_ENERGY BIT(15)

struct capacity_mock {
	uint16_t mode;
	uint16_t raw;
	int failing_reg;
	unsigned int writes;
	bool pause_mode_read;
	struct k_sem mode_read;
	struct k_sem resume_read;
};

static struct capacity_mock *capacity_mock_state(void)
{
	static struct capacity_mock state;

	return &state;
}

static int capacity_mock_transfer(const struct emul *target, struct i2c_msg *msgs, int num_msgs,
				  int addr)
{
	struct capacity_mock *state = capacity_mock_state();
	uint8_t reg = msgs[0].buf[0];

	ARG_UNUSED(target);
	ARG_UNUSED(addr);

	if (num_msgs == 2 && msgs[0].len == 1 && (msgs[1].flags & I2C_MSG_READ) != 0) {
		if (reg == state->failing_reg) {
			return -EIO;
		}
		if (reg == CAPACITY_MODE_REG) {
			uint16_t mode = state->mode;

			if (state->pause_mode_read) {
				state->pause_mode_read = false;
				k_sem_give(&state->mode_read);
				k_sem_take(&state->resume_read, K_FOREVER);
			}
			sys_put_le16(mode, msgs[1].buf);
			return 0;
		}
		if (reg == 0x0fU || reg == 0x10U || reg == 0x18U) {
			sys_put_le16(state->raw, msgs[1].buf);
			return 0;
		}
	} else if (reg == CAPACITY_MODE_REG) {
		if (num_msgs == 1 && msgs[0].len == 3) {
			state->mode = sys_get_le16(&msgs[0].buf[1]);
		} else if (num_msgs == 2 && msgs[1].len == 2 &&
			   (msgs[1].flags & I2C_MSG_READ) == 0) {
			state->mode = sys_get_le16(msgs[1].buf);
		} else {
			return -EIO;
		}
		state->writes++;
		return 0;
	}

	return -ENOSYS;
}

static void capacity_mock_install(const struct emul *emul)
{
	static struct i2c_emul_api api = {.transfer = capacity_mock_transfer};
	struct capacity_mock *state = capacity_mock_state();

	*state = (struct capacity_mock){.raw = 1U, .failing_reg = -1};
	k_sem_init(&state->mode_read, 0, 1);
	k_sem_init(&state->resume_read, 0, 1);
	emul->bus.i2c->mock_api = &api;
}

static void capacity_test_modes(const struct device *dev)
{
	const fuel_gauge_prop_t charge[] = {
		FUEL_GAUGE_FULL_CHARGE_CAPACITY_UAH,
		FUEL_GAUGE_REMAINING_CAPACITY_UAH,
		FUEL_GAUGE_DESIGN_CAPACITY_MAH,
	};
	const fuel_gauge_prop_t energy[] = {
		FUEL_GAUGE_FULL_ENERGY_10_UWH,
		FUEL_GAUGE_REMAINING_ENERGY_10_UWH,
		FUEL_GAUGE_DESIGN_ENERGY_10_MWH,
	};
	const uint16_t raw_values[] = {0U, 1U, 1234U, UINT16_MAX};
	struct capacity_mock *state = capacity_mock_state();

	for (size_t mode = 0; mode < 2; mode++) {
		/* Preserve unrelated mode bits as well as CAPACITY_MODE. */
		state->mode = BIT(0) | BIT(14) | (mode == 1 ? CAPACITY_MODE_ENERGY : 0U);
		for (size_t n = 0; n < ARRAY_SIZE(raw_values); n++) {
			state->raw = raw_values[n];
			for (size_t i = 0; i < ARRAY_SIZE(charge); i++) {
				union fuel_gauge_prop_val val = {.custom_uint = UINT32_MAX};
				const fuel_gauge_prop_t *valid = mode == 0 ? charge : energy;
				const fuel_gauge_prop_t *invalid = mode == 0 ? energy : charge;

				zassert_ok(fuel_gauge_get_prop(dev, valid[i], &val));
				if (i == 2) {
					zassert_equal(mode == 0 ? val.design_cap_mah
								: val.design_energy_10_mwh,
						      state->raw);
				} else {
					uint32_t actual;

					if (mode == 0) {
						actual = i == 0 ? val.full_charge_capacity_uah
								: val.remaining_capacity_uah;
					} else {
						actual = i == 0 ? val.full_energy_10_uwh
								: val.remaining_energy_10_uwh;
					}
					zassert_equal(actual, state->raw * 1000U);
				}
				val.custom_uint = UINT32_MAX;
				zassert_equal(fuel_gauge_get_prop(dev, invalid[i], &val), -ENODATA);
				zassert_equal(val.custom_uint, UINT32_MAX);
			}
		}
		union fuel_gauge_prop_val mode_val;

		zassert_ok(fuel_gauge_get_prop(dev, FUEL_GAUGE_SBS_MODE, &mode_val));
		zassert_equal(mode_val.sbs_mode,
			      BIT(0) | BIT(14) | (mode == 1 ? CAPACITY_MODE_ENERGY : 0U));
		zassert_equal(state->writes, 0U, "capacity reads wrote to the battery");
	}
}

static void capacity_test_errors(const struct device *dev)
{
	const fuel_gauge_prop_t props[] = {
		FUEL_GAUGE_FULL_CHARGE_CAPACITY_UAH, FUEL_GAUGE_REMAINING_CAPACITY_UAH,
		FUEL_GAUGE_DESIGN_CAPACITY_MAH,      FUEL_GAUGE_FULL_ENERGY_10_UWH,
		FUEL_GAUGE_REMAINING_ENERGY_10_UWH,  FUEL_GAUGE_DESIGN_ENERGY_10_MWH,
	};
	const uint8_t registers[] = {0x10U, 0x0fU, 0x18U, 0x10U, 0x0fU, 0x18U};
	struct capacity_mock *state = capacity_mock_state();

	for (size_t i = 0; i < ARRAY_SIZE(props); i++) {
		state->mode = i < 3 ? 0U : CAPACITY_MODE_ENERGY;
		for (size_t n = 0; n < 2; n++) {
			union fuel_gauge_prop_val val = {.custom_uint = UINT32_MAX};

			state->failing_reg = n == 0 ? CAPACITY_MODE_REG : registers[i];
			zassert_equal(fuel_gauge_get_prop(dev, props[i], &val), -EIO);
			zassert_equal(val.custom_uint, UINT32_MAX);
		}
	}
	zassert_equal(state->writes, 0U);
}

/* Compatibility tests intentionally use the deprecated spellings. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
static void capacity_test_aliases(const struct device *dev)
{
	const fuel_gauge_prop_t props[] = {
		FUEL_GAUGE_FULL_CHARGE_CAPACITY,
		FUEL_GAUGE_REMAINING_CAPACITY,
		FUEL_GAUGE_DESIGN_CAPACITY,
	};
	struct capacity_mock *state = capacity_mock_state();
	union fuel_gauge_prop_val val;

	BUILD_ASSERT(FUEL_GAUGE_FULL_CHARGE_CAPACITY == FUEL_GAUGE_FULL_CHARGE_CAPACITY_UAH);
	BUILD_ASSERT(FUEL_GAUGE_REMAINING_CAPACITY == FUEL_GAUGE_REMAINING_CAPACITY_UAH);
	BUILD_ASSERT(FUEL_GAUGE_DESIGN_CAPACITY == FUEL_GAUGE_DESIGN_CAPACITY_MAH);
	BUILD_ASSERT(sizeof(val.full_charge_capacity_uah) == sizeof(uint32_t));
	BUILD_ASSERT(sizeof(val.remaining_capacity_uah) == sizeof(uint32_t));
	BUILD_ASSERT(sizeof(val.design_cap_mah) == sizeof(uint16_t));
	BUILD_ASSERT(sizeof(val.full_energy_10_uwh) == sizeof(uint32_t));
	BUILD_ASSERT(sizeof(val.remaining_energy_10_uwh) == sizeof(uint32_t));
	BUILD_ASSERT(sizeof(val.design_energy_10_mwh) == sizeof(uint16_t));

	for (size_t i = 0; i < ARRAY_SIZE(props); i++) {
		state->mode = 0U;
		zassert_ok(fuel_gauge_get_prop(dev, props[i], &val));
		if (i == 0) {
			zassert_equal(val.full_charge_capacity, val.full_charge_capacity_uah);
		} else if (i == 1) {
			zassert_equal(val.remaining_capacity, val.remaining_capacity_uah);
		} else {
			zassert_equal(val.design_cap, val.design_cap_mah);
		}
		state->mode = CAPACITY_MODE_ENERGY;
		zassert_equal(fuel_gauge_get_prop(dev, props[i], &val), -ENODATA);
	}
}
#pragma GCC diagnostic pop

struct capacity_thread_context {
	const struct device *dev;
	union fuel_gauge_prop_val val;
	int result;
	struct k_sem started;
	struct k_sem done;
};

static void capacity_reader(void *arg, void *unused1, void *unused2)
{
	struct capacity_thread_context *ctx = arg;

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ctx->result = fuel_gauge_get_prop(ctx->dev, FUEL_GAUGE_REMAINING_CAPACITY_UAH, &ctx->val);
}

static void capacity_writer(void *arg, void *unused1, void *unused2)
{
	struct capacity_thread_context *ctx = arg;

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ctx->val.sbs_mode = CAPACITY_MODE_ENERGY;
	k_sem_give(&ctx->started);
	ctx->result = fuel_gauge_set_prop(ctx->dev, FUEL_GAUGE_SBS_MODE, ctx->val);
	k_sem_give(&ctx->done);
}

static void capacity_test_serialization(const struct device *dev)
{
	static K_THREAD_STACK_DEFINE(reader_stack, 2048);
	static K_THREAD_STACK_DEFINE(writer_stack, 2048);
	static struct k_thread reader;
	static struct k_thread writer;
	struct capacity_thread_context read_ctx = {.dev = dev};
	struct capacity_thread_context write_ctx = {.dev = dev};
	struct capacity_mock *state = capacity_mock_state();

	state->pause_mode_read = true;
	k_sem_init(&write_ctx.started, 0, 1);
	k_sem_init(&write_ctx.done, 0, 1);
	k_thread_create(&reader, reader_stack, K_THREAD_STACK_SIZEOF(reader_stack), capacity_reader,
			&read_ctx, NULL, NULL, 5, 0, K_NO_WAIT);
	zassert_ok(k_sem_take(&state->mode_read, K_SECONDS(1)));
	k_thread_create(&writer, writer_stack, K_THREAD_STACK_SIZEOF(writer_stack), capacity_writer,
			&write_ctx, NULL, NULL, 5, 0, K_NO_WAIT);
	zassert_ok(k_sem_take(&write_ctx.started, K_SECONDS(1)));

	/* The writer must wait until the complete capacity read has finished. */
	int ret = k_sem_take(&write_ctx.done, K_MSEC(20));

	k_sem_give(&state->resume_read);
	zassert_ok(k_thread_join(&reader, K_SECONDS(1)));
	zassert_ok(k_thread_join(&writer, K_SECONDS(1)));
	zassert_equal(ret, -EAGAIN);
	zassert_ok(read_ctx.result);
	zassert_equal(read_ctx.val.remaining_capacity_uah, 1000U);
	zassert_ok(write_ctx.result);
	zassert_equal(state->mode, CAPACITY_MODE_ENERGY);
	zassert_equal(state->writes, 1U);
}

#endif /* TESTS_DRIVERS_FUEL_GAUGE_COMMON_CAPACITY_H_ */
