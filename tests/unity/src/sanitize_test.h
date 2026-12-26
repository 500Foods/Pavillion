#ifndef PAV_SANITIZE_TEST_H
#define PAV_SANITIZE_TEST_H

void test_sanitize_links_and_remote(void);
void test_sanitize_newsletter(void);
void test_sanitize_hostile_dir(void);
void test_sanitize_huge(void);
void test_sanitize_extra_property(void);
void test_sanitize_dashboard(void);
void test_sanitize_svg_href_and_tip(void);
void test_sanitize_font_face(void);
void test_sanitize_css_filter(void);
void test_sanitize_lazy_paint(void);
void test_sanitize_anchor_text(void);
void test_sanitize_bad_pane(void);
void test_sanitize_trusted_checkbox(void);
void test_sanitize_url_space(void);
void test_sanitize_selectors(void);
void test_sanitize_compose(void);
void test_remote_substitute_embeds_images(void);
void test_remote_substitute_limits(void);

#endif
