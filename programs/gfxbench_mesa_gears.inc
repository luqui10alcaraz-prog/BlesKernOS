/* Brian Paul, Mesa demos gears.c: public domain. Original geometry, GL calls redirected to NGS3D. Source: https://github.com/mirror/mesa-demos/blob/main/src/demos/gears.c */
static void
gear(GLfloat inner_radius, GLfloat outer_radius, GLfloat width,
  GLint teeth, GLfloat tooth_depth)
{
  GLint i;
  GLfloat r0, r1, r2;
  GLfloat angle, da;
  GLfloat u, v, len;

  r0 = inner_radius;
  r1 = outer_radius - tooth_depth / 2.0;
  r2 = outer_radius + tooth_depth / 2.0;

  da = 2.0 * M_PI / teeth / 4.0;

  p_glShadeModel(GL_FLAT);

  p_glNormal3f(0.0, 0.0, 1.0);

  /* draw front face */
  p_glBegin(GL_QUAD_STRIP);
  for (i = 0; i <= teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;
    p_glVertex3f(r0 * cos(angle), r0 * sin(angle), width * 0.5);
    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), width * 0.5);
    if (i < teeth) {
      p_glVertex3f(r0 * cos(angle), r0 * sin(angle), width * 0.5);
      p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), width * 0.5);
    }
  }
  p_glEnd();

  /* draw front sides of teeth */
  p_glBegin(GL_QUADS);
  da = 2.0 * M_PI / teeth / 4.0;
  for (i = 0; i < teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;

    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), width * 0.5);
    p_glVertex3f(r2 * cos(angle + da), r2 * sin(angle + da), width * 0.5);
    p_glVertex3f(r2 * cos(angle + 2 * da), r2 * sin(angle + 2 * da), width * 0.5);
    p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), width * 0.5);
  }
  p_glEnd();

  p_glNormal3f(0.0, 0.0, -1.0);

  /* draw back face */
  p_glBegin(GL_QUAD_STRIP);
  for (i = 0; i <= teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;
    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), -width * 0.5);
    p_glVertex3f(r0 * cos(angle), r0 * sin(angle), -width * 0.5);
    if (i < teeth) {
      p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), -width * 0.5);
      p_glVertex3f(r0 * cos(angle), r0 * sin(angle), -width * 0.5);
    }
  }
  p_glEnd();

  /* draw back sides of teeth */
  p_glBegin(GL_QUADS);
  da = 2.0 * M_PI / teeth / 4.0;
  for (i = 0; i < teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;

    p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), -width * 0.5);
    p_glVertex3f(r2 * cos(angle + 2 * da), r2 * sin(angle + 2 * da), -width * 0.5);
    p_glVertex3f(r2 * cos(angle + da), r2 * sin(angle + da), -width * 0.5);
    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), -width * 0.5);
  }
  p_glEnd();

  /* draw outward faces of teeth */
  p_glBegin(GL_QUAD_STRIP);
  for (i = 0; i < teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;

    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), width * 0.5);
    p_glVertex3f(r1 * cos(angle), r1 * sin(angle), -width * 0.5);
    u = r2 * cos(angle + da) - r1 * cos(angle);
    v = r2 * sin(angle + da) - r1 * sin(angle);
    len = sqrt(u * u + v * v);
    u /= len;
    v /= len;
    p_glNormal3f(v, -u, 0.0);
    p_glVertex3f(r2 * cos(angle + da), r2 * sin(angle + da), width * 0.5);
    p_glVertex3f(r2 * cos(angle + da), r2 * sin(angle + da), -width * 0.5);
    p_glNormal3f(cos(angle), sin(angle), 0.0);
    p_glVertex3f(r2 * cos(angle + 2 * da), r2 * sin(angle + 2 * da), width * 0.5);
    p_glVertex3f(r2 * cos(angle + 2 * da), r2 * sin(angle + 2 * da), -width * 0.5);
    u = r1 * cos(angle + 3 * da) - r2 * cos(angle + 2 * da);
    v = r1 * sin(angle + 3 * da) - r2 * sin(angle + 2 * da);
    p_glNormal3f(v, -u, 0.0);
    p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), width * 0.5);
    p_glVertex3f(r1 * cos(angle + 3 * da), r1 * sin(angle + 3 * da), -width * 0.5);
    p_glNormal3f(cos(angle), sin(angle), 0.0);
  }

  p_glVertex3f(r1 * cos(0), r1 * sin(0), width * 0.5);
  p_glVertex3f(r1 * cos(0), r1 * sin(0), -width * 0.5);

  p_glEnd();

  p_glShadeModel(GL_SMOOTH);

  /* draw inside radius cylinder */
  p_glBegin(GL_QUAD_STRIP);
  for (i = 0; i <= teeth; i++) {
    angle = i * 2.0 * M_PI / teeth;
    p_glNormal3f(-cos(angle), -sin(angle), 0.0);
    p_glVertex3f(r0 * cos(angle), r0 * sin(angle), -width * 0.5);
    p_glVertex3f(r0 * cos(angle), r0 * sin(angle), width * 0.5);
  }
  p_glEnd();

}
