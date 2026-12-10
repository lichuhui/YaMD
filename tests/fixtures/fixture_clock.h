/* A clock the test advances by hand, so a timer fires when the test says so
 * and never because a machine was slow (docs/06 §6.2.5 "确定").
 */
#ifndef YAMD_TESTS_FIXTURE_CLOCK_H
#define YAMD_TESTS_FIXTURE_CLOCK_H

/* Installs the fixture clock at zero; returns the previous behaviour by
 * restoring through yamd_fixture_clock_uninstall. */
void yamd_fixture_clock_install(void);
void yamd_fixture_clock_uninstall(void);
void yamd_fixture_clock_advance(double seconds);
void yamd_fixture_clock_set(double seconds);
double yamd_fixture_clock_value(void);

#endif /* YAMD_TESTS_FIXTURE_CLOCK_H */
