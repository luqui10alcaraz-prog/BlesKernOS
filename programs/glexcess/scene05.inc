/*
GLExcess v1.0 Demo
Copyright (C) 2001-2003 Paolo Martella

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/









#define MAX_EMBOSS (GLfloat)0.01f

static Texture c_Text[16];



static bool c_init_pending=true;
static bool c_first=true;

static GLfloat c_time=0;
static GLUquadricObj *c_quadratic;

static bool c_emboss=false;
static bool c_fader=false;

static GLfloat c_FogColor[]={ 1.0f, 1.0f, 1.0f, 1.0f };
static int c_x, c_y;

static int c_count=0;
static GLfloat	c_xrot;				// X Rotation ( NEW )
static GLfloat	c_yrot;				// Y Rotation ( NEW )
static GLfloat	c_zrot;				// Z Rotation ( NEW )
static GLfloat c_zeta=0.0f;
static GLfloat c_factor=1.0f;
static GLfloat c_maxshd=1.0f;

static int c_maxnum=0;
// static GLfloat c_Gray[]= {0.5f,0.5f,0.5f,1.0f};

static GLfloat c_shad=1.0f;
static GLfloat c_data[20]=
{
		// FRONT FACE
		0.0f, 0.0f,		-1.0f, -1.0f, +1.0f,
		1.0f, 0.0f,		+1.0f, -1.0f, +1.0f,
		1.0f, 1.0f,		+1.0f, +1.0f, +1.0f,
		0.0f, 1.0f,		-1.0f, +1.0f, +1.0f,
};

//static GLuint	c_text[1];
//static GLuint  c_bump[1];
//static GLuint  c_invbump[1];
static GLfloat c_radius=0.0f;

enum { c_num=50 };
enum { c_numpart=10 };
static int c_ci[c_numpart];

typedef struct
{
	GLfloat size;
	GLfloat phase;
	GLfloat freq;
	GLfloat amp;
	GLfloat spd;
	GLfloat c_y;
	bool twice;
	int r;
	int g;
	int b;
	int a;
}
c_part;

static c_part c_parts[2*c_num];
static c_part c_fire[c_numpart][c_num];

static GLfloat c_LightAmbient[]=		{ 0.5f, 0.5f, 0.5f, 1.0f };
static GLfloat c_LightDiffuse[]=		{ 0.5f, 0.5f, 0.5f, 1.0f };
static GLfloat c_LightPosition[]=	{ 0.0f, 8.0f, -20.0f, 1.0f };

void c_initLights(void)
{
	p_glLightfv( GL_LIGHT1, GL_AMBIENT, c_LightAmbient);		// Load Light-Parameters into GL_LIGHT1
	p_glLightfv( GL_LIGHT1, GL_DIFFUSE, c_LightDiffuse);
	p_glLightfv( GL_LIGHT1, GL_POSITION, c_LightPosition);
	p_glEnable(GL_LIGHT1);
}

void c_InitGL()
{
 c_first=true;c_emboss=false;c_fader=false;c_count=0;c_shad=1.0f;c_time=0;

	c_maxnum=0;
	c_zeta=0.0f;
	c_factor=1.0f;
	c_maxshd=1.0f;
	c_radius=0.0f;

	p_glMatrixMode(GL_PROJECTION);
	p_glLoadIdentity();
	gluPerspective(45.0f,(GLfloat)W/(GLfloat)H,0.1f,30.0f);
	p_glMatrixMode(GL_MODELVIEW);
	p_glLoadIdentity();

	xs_load(&c_Text[1],"star.raw");
	xs_load(&c_Text[2],"esaflr.raw");
	xs_load(&c_Text[3],"rusty3.raw");
	xs_load(&c_Text[4],"noise1.raw");
	xs_load(&c_Text[5],"lightmask.raw");
	xs_load(&c_Text[6],"text.raw");
	xs_load(&c_Text[7],"spot.raw");
	xs_load(&c_Text[8],"envmap.raw");
	xs_load(&c_Text[9],"sh1.raw");
	xs_load(&c_Text[10],"bump5.raw");
	xs_load(&c_Text[11],"floor1.raw");
	xs_load(&c_Text[12],"bumphalf.raw");
	xs_load(&c_Text[13],"mamor.raw");
	xs_load(&c_Text[14],"bumpinvhalf.raw");

	p_glShadeModel(GL_SMOOTH);
	p_glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	p_glClearDepth(1.0f);
	p_glEnable(GL_DEPTH_TEST);
	p_glDepthFunc(GL_LEQUAL);
	p_glEnable(GL_LIGHTING);
	p_glEnable(GL_LIGHT1);


	p_glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);	// Really Nice Perspective Calculations
	p_glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	p_glEnable(GL_TEXTURE_2D);


	p_glFogf(GL_FOG_MODE,GL_LINEAR);
	p_glFogf(GL_FOG_START,9.0f);
	p_glFogf(GL_FOG_END,28.0f);
	p_glFogf(GL_FOG_DENSITY,0.075f);
	c_FogColor[0]=0.0f;
	c_FogColor[1]=0.0f;
	c_FogColor[2]=0.0f;
	p_glFogfv(GL_FOG_COLOR,c_FogColor);
	p_glEnable(GL_FOG);

	p_glDisable(GL_CULL_FACE);
	p_glEnable(GL_DEPTH_TEST);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glDisable(GL_LIGHTING);
	p_glEnable(GL_BLEND);

	for (c_x=0; c_x<c_numpart; c_x++)
	{
		for (c_y=0; c_y<c_num; c_y++)
		{
			if((c_x==0)||(c_x==1))
			{
				c_parts[c_y+50*c_x].size=.001*((GLfloat)(xs_rand()%1000));
				c_parts[c_y+50*c_x].phase=3.1415+.002*((GLfloat)(xs_rand()%1000));
				c_parts[c_y+50*c_x].freq=.001*((GLfloat)(xs_rand()%1000));
				c_parts[c_y+50*c_x].spd=.001*((GLfloat)(xs_rand()%1000));
				c_parts[c_y+50*c_x].amp=.001*((GLfloat)(xs_rand()%1000));
				c_parts[c_y+50*c_x].c_y=0.0f;
				c_parts[c_y+50*c_x].r=192+xs_rand()%15;
				c_parts[c_y+50*c_x].g=192+xs_rand()%15;
				c_parts[c_y+50*c_x].b=224+xs_rand()%31;
				c_parts[c_y+50*c_x].a=192+xs_rand()%63;
			}

			c_fire[c_x][c_y].size=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[c_x][c_y].freq=.001*((GLfloat)(xs_rand()%1000));
			c_fire[c_x][c_y].spd=.001*((GLfloat)(xs_rand()%1000));
			c_fire[c_x][c_y].amp=.001*((GLfloat)(xs_rand()%1000));
			c_fire[c_x][c_y].c_y=0.0f;
			c_fire[c_x][c_y].r=128+xs_rand()%128;
			c_fire[c_x][c_y].g=64+xs_rand()%64;
			c_fire[c_x][c_y].b=32+xs_rand()%32;
			c_fire[c_x][c_y].a=xs_rand()%128;
			c_fire[c_x][c_y].twice=true;
		}
		c_ci[c_x]=0;
	}

	xs_use(&c_Text[1]);
	c_quadratic=gluNewQuadric();
	gluQuadricNormals(c_quadratic, GLU_SMOOTH);
	gluQuadricTexture(c_quadratic, GL_TRUE);
	c_initLights();

	c_parts[0].size=1.75f;
	c_parts[0].phase=3.1415f/.9f;
	c_parts[0].freq=-.5;
	c_parts[0].a=255;
	c_parts[0].spd=.25f;

	c_parts[1].size=1.75f;
	c_parts[1].phase=-3.1415f/.8f;
	c_parts[1].freq=-.5;
	c_parts[1].a=255;
	c_parts[1].spd=.25f;
}

void c_VMatMult(GLfloat *M, GLfloat *v)
{
	GLfloat res[3];
	res[0]=M[ 0]*v[0]+M[ 1]*v[1]+M[ 2]*v[2]+M[ 3]*v[3];
	res[1]=M[ 4]*v[0]+M[ 5]*v[1]+M[ 6]*v[2]+M[ 7]*v[3];
	res[2]=M[ 8]*v[0]+M[ 9]*v[1]+M[10]*v[2]+M[11]*v[3];;
	v[0]=res[0];
	v[1]=res[1];
	v[2]=res[2];
	v[3]=M[15];			// homogenous coordinate
}

void c_SetUpBumps(GLfloat *n, GLfloat *c_ci, GLfloat *l, GLfloat *s, GLfloat *t)
{
	GLfloat v[3];							// vertex from current position to light
	GLfloat lenQ;							// used to normalize

	// calculate v from current vector c_ci to lightposition and normalize v
	v[0]=l[0]-c_ci[0];
	v[1]=l[1]-c_ci[1];
	v[2]=l[2]-c_ci[2];
	lenQ=(GLfloat) sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
	v[0]/=lenQ;		v[1]/=lenQ;		v[2]/=lenQ;
	// project v such that we get two values along each c_texture-coordinat axis.
	c_ci[0]=(s[0]*v[0]+s[1]*v[1]+s[2]*v[2])*MAX_EMBOSS;
	c_ci[1]=(t[0]*v[0]+t[1]*v[1]+t[2]*v[2])*MAX_EMBOSS;
}

void c_drawtrap(GLfloat top, GLfloat bot, GLfloat h)
{
	p_glPushMatrix();
	p_glTranslatef(0,-0.5f*h,0);
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f);
		p_glVertex3f(-0.5f*bot,-0.5f*h,0.0f);
		p_glTexCoord2f(1.0f, 0.0f);
		p_glVertex3f(0.5f*bot,-0.5f*h,0.0f);
		p_glTexCoord2f(1.0f, 1.0f);
		p_glVertex3f(0.5f*top,0.5f*h,0.0f);
		p_glTexCoord2f(0.0f, 1.0f);
		p_glVertex3f(-0.5f*top,0.5f*h,0.0f);
	p_glEnd();
	p_glPopMatrix();
}

void c_drawcyl1(int subdiv,GLfloat fact,GLfloat ratio,GLfloat angle)
{
	GLfloat a=1.0f;
	GLfloat b=1.0f;
	p_glBegin(GL_QUAD_STRIP);
	for (int i=0; i<=subdiv; i++)
	{
		p_glTexCoord2f(1.0f,ratio*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(fact,a*cos((angle/subdiv)*i*2*3.1415/360.0f),b*sin((angle/subdiv)*i*2*3.1415/360.0f));
		p_glTexCoord2f(0.0f,ratio*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(-fact,a*cos((angle/subdiv)*i*2*3.1415/360.0f),b*sin((angle/subdiv)*i*2*3.1415/360.0f));
	}
	p_glEnd();
}

void c_drawdisk(int subdiv,GLfloat fact,GLfloat ratio)
{
	GLfloat a=fact;
	GLfloat b=fact;
	p_glBegin(GL_TRIANGLE_FAN);
	p_glTexCoord2f(0.5f,0.5f);
	p_glVertex3f(0.0f,0.0f,0.0f);
	for (int i=0; i<=subdiv; i++)
	{
		p_glTexCoord2f(.5+.5*cos((360.0f/subdiv)*i*2*3.1415/360.0f),.5+.5*sin((360.0f/subdiv)*i*2*3.1415/360.0f));
		p_glVertex3f(a*cos((360.0f/subdiv)*i*2*3.1415/360.0f),b*sin((360.0f/subdiv)*i*2*3.1415/360.0f),0);
	}
	p_glEnd();
}

void c_drawquad(GLfloat size)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 0.0f);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 1.0f);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f, 1.0f);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void c_drawquadm(GLfloat size, GLfloat tex, GLfloat tey)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*tex, 0.0f);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*tex, 1.0f*tey);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f, 1.0f*tey);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void c_drawquadm0(GLfloat size, GLfloat tex, GLfloat tey, int cl,GLfloat off)
{
	p_glBegin(GL_QUADS);
		p_glColor4ub(cl,cl,cl,cl);
		p_glTexCoord2f(0.0f, 0.0f+off);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*tex, 0.0f+off);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*tex, 1.0f*tey+off);
		p_glColor4ub(0,0,0,255);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f, 1.0f*tey+off);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void c_drawquada(GLfloat size,GLfloat tex)
{
	p_glBegin(GL_QUADS);
		p_glColor4f(0.25f,0.25f,0.25f,1.0f);
		p_glTexCoord2f(0.0f, 0.0f-c_zeta);
		p_glVertex3f(-0.5f*size,-0.5f*size,0);
		p_glTexCoord2f(1.0f, 0.0f-c_zeta);
		p_glVertex3f(0.5f*size,-0.5f*size,0);
		p_glTexCoord2f(1.0f, 1.0f*tex-c_zeta);
		p_glColor4f(1.0f,1.0f,1.0f,1.0f);
		p_glVertex3f(0.5f*size,0.5f*size,0);
		p_glTexCoord2f(0.0f, 1.0f*tex-c_zeta);
		p_glVertex3f(-0.5f*size,0.5f*size,0);
	p_glEnd();
}

void c_drawquad0(int subdiv,GLfloat fact,GLfloat ratio)
{
	GLfloat a=3.0f;
	GLfloat b=1.75f;
	p_glBegin(GL_QUAD_STRIP);
	p_glTexCoord2f(1.0f,0.0f);
	p_glVertex3f(fact,a,-b);
	p_glTexCoord2f(0.0f,0.0f);
	p_glVertex3f(-fact,a,-b);
	for (int i=0; i<=subdiv; i++)
	{
		p_glTexCoord2f(1.0f,.5f+.5f*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(fact,a*cos((75.0f/subdiv)*i*2*3.1415/360.0f),b*sin((75.0f/subdiv)*i*2*3.1415/360.0f));
		p_glTexCoord2f(0.0f,.5f+.5f*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(-fact,a*cos((75.0f/subdiv)*i*2*3.1415/360.0f),b*sin((75.0f/subdiv)*i*2*3.1415/360.0f));
	}
	p_glEnd();
}

void c_drawcone(int sgn, GLfloat val)
{
	p_glEnable(GL_DEPTH_TEST);
	p_glColor4f(.2+val,.2+val,.2+val,1.0f);
	p_glPushMatrix();
	p_glScalef(.5,1,1);
	p_glTranslatef(sgn*.75,-.1,0);
	p_glRotatef(90,0,1,0);
	p_glEnable(GL_TEXTURE_GEN_S);
	p_glEnable(GL_TEXTURE_GEN_T);
	xs_use(&c_Text[8]);
	p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glRotatef(c_radius*8,0,0,1);
	glutSolidTorus(.1,.05,4,20);
	p_glPopMatrix();
	p_glColor4f(.5+val/2,.5+val/2,.5+val/2,1.0f);
	p_glPushMatrix();
	if (sgn==1) p_glTranslatef(.075,-.1,0); else
	p_glTranslatef(-.4,-.1,0);
	p_glRotatef(90,0,1,0);
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[7]);
	gluCylinder(c_quadratic,.03,.03,.35,10,1);
	p_glPopMatrix();
	p_glPushMatrix();
	p_glRotatef(sgn*30,0,0,1);
	p_glRotatef(90,0,0,1);
	p_glRotatef(-90,0,1,0);
	p_glColor4ub(255,255,255,255);
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[3]);
	xs_use(&c_Text[4]);
	glutSolidCone(.05,.5,4,4);
	p_glTranslatef(0,0,.07);
	gluCylinder(c_quadratic,.06,.05,.1,10,1);
	p_glDisable(GL_TEXTURE_GEN_S);
	p_glDisable(GL_TEXTURE_GEN_T);
	p_glPopMatrix();
	p_glDisable(GL_DEPTH_TEST);
}

void c_Clean(void)
{
	xs_kill(&c_Text[1]);
	xs_kill(&c_Text[2]);
	xs_kill(&c_Text[3]);
	xs_kill(&c_Text[4]);
	xs_kill(&c_Text[5]);
	xs_kill(&c_Text[6]);
	xs_kill(&c_Text[7]);
	xs_kill(&c_Text[8]);
	xs_kill(&c_Text[9]);
	xs_kill(&c_Text[10]);
	xs_kill(&c_Text[11]);
	xs_kill(&c_Text[12]);
	xs_kill(&c_Text[13]);
	xs_kill(&c_Text[14]);

	c_init_pending=true;
}

bool c_DrawGLScene(GLfloat globtime)
{
	if (c_init_pending){c_InitGL();c_init_pending=false;}
	c_time=5*globtime;
	if (-c_radius<20.0f)
	{
		c_count++;
	}
	else if (c_first)
	{
		c_factor=800.0f/(GLfloat)c_count;
		c_first=false;
	}

	if (-c_radius<108.15f) c_zeta=.095f*(-c_radius-20.0f)+1.5f;
	else if (-c_radius<113.15f) c_zeta=9.575f+0.3f*(-cos(((-c_radius-108.15f)/5.0f)*3.1415f/2.0f+3.1415f/2.0f)+1.0f);

	if (-c_radius<10.0f)
	{
		c_xrot=-2.0f-7.0f*(cos((-c_radius/10.0f)*3.1415f)+1.0f);
		c_yrot=-10.0f;
		c_zrot=-3.0f;
		c_zeta=1.0f;
	}
	else
	if (-c_radius<15.0f)
	{
		c_zrot=-3.0f-.5f*(-cos(((-c_radius-10.0f)/5.0f)*3.1415f)+1.0f);
		c_yrot=-10.0f+3.5f*(-cos(((-c_radius-10.0f)/5.0f)*3.1415f)+1.0f);
		c_zeta=1.0f;
	}
	else
	if (-c_radius<20.0f)
	{
		c_zrot=-4.0f+2.0f*(-cos(((-c_radius-15.0f)/5.0f)*3.1415f)+1.0f);
		c_xrot=-2.0f+1.0f*(-cos(((-c_radius-15.0f)/5.0f)*3.1415f)+1.0f);
		c_zeta=1.0f+0.5f*(-cos(((-c_radius-15.0f)/5.0f)*3.1415f/2.0f)+1.0f);
	}
	else
	if (-c_radius<30.0f)
	{
		c_yrot=-3.0f+4.0f*(-cos(((-c_radius-20.0f)/5.0f)*3.1415f)+1.0f)-2.5*(-cos(((-c_radius-20.0f)/10.0f)*3.1415f)+1.0f);
		c_xrot=-1.0f+1.0f*(cos(((-c_radius-20.0f)/5.0f)*3.1415f));
	}
	else
	if (-c_radius<40.0f)
	{
		c_yrot=-8.0+3.0f*(-cos(((-c_radius-30.0f)/5.0f)*3.1415f)+1.0f)+4.0f*(-cos(((-c_radius-30.0f)/10.0f)*3.1415f)+1.0f);
		c_xrot=2.0-2.0f*(cos(((-c_radius-30.0f)/5.0f)*3.1415f));
	}
	else
	if (-c_radius<90.0f)
	{
		c_yrot=(cos((-c_radius-65.0f)*3.1415f/25.0f)+1.0f)*1.5f*(sin(((-c_radius-40.0f)/20.0f)*3.1415f))*(sin(((-c_radius-40.0f)/20.0f)*3.1415f));
		c_xrot=1.0f*(-cos(((-c_radius-40.0f)/12.5f)*3.1415f)+1.0f)-.5f*(-cos(((-c_radius-40.0f)/6.25f)*3.1415f)+1.0f);
	}

	if ((-c_radius>35.0f)&&(-c_radius<75.0f))
	{
		c_zrot=.5f*(-cos(((-c_radius-35.0f)/10.0f)*3.1415f)+1.0f)-1.0f*(-cos(((-c_radius-35.0f)/5.0f)*3.1415f)+1.0f);
	}

	if ((-c_radius>130.0f)&&(-c_radius<150.0f))
	{
		c_xrot=9.0f*(-cos((-c_radius-130.0f)*3.1415f/40.0f)+1.0f);
		c_zeta=10.1745f+.5f*(-cos((-c_radius-130.0f)*3.1415f/40.0f)+1.0f);
		c_fader=true;
	}
	p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	p_glEnable(GL_FOG);

	if (c_ci[9]>=2)
	{
		GLfloat c_ci[4]={0.0f,0.0f,0.0f,1.0f};
		GLfloat n[4]={0.0f,0.0f,0.0f,1.0f};
		GLfloat s[4]={0.0f,0.0f,0.0f,1.0f};
		GLfloat t[4]={0.0f,0.0f,0.0f,1.0f};
		GLfloat l[4];
		GLfloat Minv[16];

		// Build inverse Modelview Matrix c_first. This substitutes one Push/Pop with one p_glLoadIdentity();
		// Simply build it by doing all transformations negated and in reverse order.
		p_glColor4ub(255,255,255,255);
		p_glLoadIdentity();
		p_glRotatef(-c_yrot,0.0f,1.0f,0.0f);
		p_glRotatef(-c_xrot,1.0f,0.0f,0.0f);
		p_glTranslatef(0.0f,0.0,-.1);
		p_glGetFloatv(GL_MODELVIEW_MATRIX,Minv);

		p_glLoadIdentity();
		p_glTranslatef(0,-5+.015*sin(c_radius)+.015*sin(30*c_zeta),0);
		p_glRotatef(5*c_xrot,1,0,0);
		p_glRotatef(5*c_yrot,0,1,0);
		p_glRotatef(5*c_zrot+.5*sin(.5f*c_radius),0,0,1);
		p_glTranslatef(0.0f,4.5f,-88+8.22*c_zeta);
		p_glRotatef(-60,1,0,0);

		// Transform the Lightposition into object coordinates:
		l[0]=c_LightPosition[0];
		l[1]=c_LightPosition[1];
		l[2]=c_LightPosition[2];
		l[3]=1.0f;					// homogenous coordinate
		c_VMatMult(Minv,l);
		p_glEnable(GL_DEPTH_TEST);
	//	PASS#1: Use c_texture "c_bump"				No Blend				No Lighting				No offset c_texture-coordinates
		xs_use(&c_Text[12]);
		p_glDisable(GL_BLEND);
		p_glDisable(GL_LIGHTING);
		c_drawdisk(30,1,0);

		p_glPushMatrix();
		p_glScalef(2,1.0,1);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[12]);
		xs_use(&c_Text[13]);
		p_glTranslatef(0,-.5,-.4);
		c_drawquadm(2,1,1);
		p_glPopMatrix();
		p_glPushMatrix();
		p_glScalef(2,1,1);
		p_glEnable(GL_BLEND);
		p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[6]);
		xs_use(&c_Text[7]);
		p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
		p_glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
		p_glTranslatef(0,-.5,-.4);
		c_drawquadm0(2,2,2,255,0);
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glDisable(GL_BLEND);
		p_glPopMatrix();

		p_glPushMatrix();
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[12]);
		xs_use(&c_Text[13]);
		p_glTranslatef(0,-1.5,-.4);
		p_glRotatef(90,1,0,0);
		p_glPushMatrix();
		p_glScalef(4,.1,1);
		p_glTranslatef(0,-.5,0);
		p_glRotatef(180,1,0,0);
		c_drawquadm0(1,1,.05,255,.5);
		p_glDisable(GL_DEPTH_TEST);
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		p_glEnable(GL_BLEND);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[6]);
		xs_use(&c_Text[7]);
		p_glColor4ub(255,255,255,250);
		c_drawquadm0(1,1,.05,192,.5);
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glDisable(GL_BLEND);
		p_glEnable(GL_DEPTH_TEST);
		p_glPopMatrix();
		p_glPopMatrix();

		p_glPushMatrix();
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[12]);
		xs_use(&c_Text[13]);
		p_glTranslatef(0,-1.5,-.5);
		p_glRotatef(60,1,0,0);
		p_glPushMatrix();
		p_glScalef(4,1.25,1);
		p_glTranslatef(0,-.5,0);
		p_glColor4ub(128,128,128,255);
		p_glRotatef(180,1,0,0);
		c_drawquadm0(1,1,.5,255,0);
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		p_glEnable(GL_BLEND);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[5]);
		xs_use(&c_Text[6]);
		c_drawquadm0(1,2,1,128,0);
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glDisable(GL_BLEND);
		p_glPopMatrix();
		p_glScalef(4,.2,1.5);
		p_glTranslatef(0,-5.5,0);
		for (int steps=0; steps<3; steps++)
		{
		p_glTranslatef(0,-.5,.5);
		p_glRotatef(90,1,0,0);
		p_glColor4ub(255,255,255,255);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[12]);	// HORIZ
		xs_use(&c_Text[13]);
		p_glPushMatrix();
		p_glRotatef(180,1,0,0);
		c_drawquadm0(1,1,.25,255,((GLfloat)steps)/4.0f);
		p_glPopMatrix();
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		p_glEnable(GL_BLEND);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[10]);
		xs_use(&c_Text[11]);
		p_glPushMatrix();
		p_glRotatef(180,1,0,0);
		c_drawquadm0(1,1,.25,160,0);
		p_glPopMatrix();
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glDisable(GL_BLEND);
		p_glTranslatef(0,.5,.5);
		p_glRotatef(-90,1,0,0);
		p_glColor4ub(128,128,128,255);
		//p_glBindTexture(GL_TEXTURE_2D, c_texture[12]);	// VERT
		xs_use(&c_Text[13]);
		p_glPushMatrix();
		p_glRotatef(180,1,0,0);
		c_drawquadm0(1,1,.125,228,((GLfloat)steps)/4.0f);
		p_glPopMatrix();
		}
		p_glPopMatrix();

		p_glColor4ub(255,255,255,255);
		p_glDisable(GL_DEPTH_TEST);
	// PASS#2:	Use c_texture "c_invbump"				Blend GL_ONE to GL_ONE				No Lighting				offset c_texture coordinates


		xs_use(&c_Text[14]);
		p_glBlendFunc(GL_ONE,GL_ONE);
		p_glDepthFunc(GL_LEQUAL);
		p_glEnable(GL_BLEND);

		p_glBegin(GL_QUADS);
			// Front Face
			n[0]=0.0f;		n[1]=0.0f;		n[2]=1.0f;
			s[0]=1.0f;		s[1]=0.0f;		s[2]=0.0f;
			t[0]=0.0f;		t[1]=1.0f;		t[2]=0.0f;
			for (int i=0; i<4; i++)
			{
				c_ci[0]=c_data[5*i+2];
				c_ci[1]=c_data[5*i+3];
				c_ci[2]=c_data[5*i+4];
				c_SetUpBumps(n,c_ci,l,s,t);
				p_glTexCoord2f(c_data[5*i]+c_ci[0], c_data[5*i+1]+c_ci[1]);
				p_glVertex3f(c_data[5*i+2], c_data[5*i+3],0);
			}
		p_glEnd();

	// PASS#3:	Use c_texture "Base"				Blend GL_DST_COLOR to GL_SRC_COLOR (multiplies by 2)				Lighting enabled				no offset c_texture-coordinates
		if (!c_emboss)
		{
			p_glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
			xs_use(&c_Text[10]);
			p_glBlendFunc(GL_DST_COLOR,GL_SRC_COLOR);
			c_drawdisk(30,1,0);
		}
		p_glEnable(GL_DEPTH_TEST);

		c_LightPosition[0]=2*cos(c_radius/3);
		c_LightPosition[1]=2*sin(2*c_radius/3);
		c_LightPosition[2]=.1;

		p_glPushMatrix();
		//p_glBindTexture(GL_TEXTURE_2D,c_texture[2]);
		xs_use(&c_Text[3]);
		p_glDisable(GL_BLEND);
		p_glTranslatef(0,0,-.2);
		p_glRotatef(90,0,1,0);

		p_glEnable(GL_BLEND);
		p_glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
		p_glDisable(GL_DEPTH_TEST);
		//p_glEnable(GL_DEPTH_TEST);
		p_glTranslatef(.35,0,0);
		p_glScalef(-1,1,1);
		p_glColor4ub(255,255,255,96);

		p_glPushMatrix();
		if (-c_radius<130.0f)
		{
			p_glRotatef(90,1,0,0);
			c_drawcyl1(30,.15,5,180.0);
		}
		else
		{
			p_glRotatef(90+(-c_radius-130.0)*3.5,1,0,0);
			c_drawcyl1(30,.15,5-(-c_radius-130.0)/35,180.0-(-c_radius-130.0)*7);
		}
		p_glPopMatrix();

		p_glRotatef(90,1,0,0);
		p_glScalef(-1,1,1);
		p_glDisable(GL_BLEND);
		p_glEnable(GL_DEPTH_TEST);
		p_glTranslatef(-.35,0,0);
		p_glColor4ub(160,160,160,255);

		c_drawcyl1(30,.2,5,180.0);

		p_glEnable(GL_BLEND);
		p_glDisable(GL_DEPTH_TEST);

		p_glPopMatrix();

		if (c_zeta>9.5)
		{
		p_glPushMatrix();
		p_glTranslatef(c_LightPosition[0]/2,c_LightPosition[1]/2,0);
		//p_glBindTexture(GL_TEXTURE_2D,c_texture[4]);
		xs_use(&c_Text[5]);
		p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
		p_glColor4f((c_zeta-9.5f)*2,(c_zeta-9.5f)*2,(c_zeta-9.5f)*2,(c_zeta-9.5f)*2);
		p_glDisable(GL_DEPTH_TEST);
		p_glRotatef(60-5*c_xrot,1,0,0);
		c_drawquad(7.6);
		p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		//p_glBindTexture(GL_TEXTURE_2D,c_texture[0]);
		xs_use(&c_Text[1]);
		p_glColor4f(1.0f,1.0f,1.0f,(c_zeta-9.5f)*2);
		c_drawquad(.5);
		//////////////////////////////////////////////////////////////////
		p_glTranslatef(0,-.5,0);
		if ((c_LightPosition[0]<1.5)&&(c_LightPosition[0]>-1.5))
		{
			if (c_LightPosition[1]<-1.7)
			{
				if (c_shad<((float)220)/255) c_shad+=((float)30*c_factor)/255;
			}
			else
			{
				if (c_shad>((float)50)/255) c_shad-=((float)50*c_factor)/255; else c_shad=0.0f;
			}
		}
		else
		if (c_LightPosition[1]<.1)
		{
			if (c_shad<((float)220)/255) c_shad+=((float)30*c_factor)/255;
		}
		else
		{
			if (c_shad>((float)30)/255) c_shad-=((float)30*c_factor)/255; else c_shad=0.0f;
		}
		p_glColor4f(1.0f,1.0f,1.0f,(c_zeta-9.5f)*c_shad);
		c_drawquad(.35);
		p_glPopMatrix();

		p_glPushMatrix();
		p_glEnable(GL_LIGHT1);
		p_glEnable(GL_LIGHTING);
		p_glLightfv( GL_LIGHT1, GL_POSITION, c_LightPosition);
		p_glPopMatrix();
		}
		p_glDisable(GL_LIGHTING);
	}

	p_glEnable(GL_DEPTH_TEST);
	p_glLoadIdentity();
	p_glTranslatef(0,-5+.015*sin(30*c_zeta)+.015*sin(c_radius),0);
	p_glRotatef(5*c_xrot,1,0,0);
	p_glRotatef(5*c_yrot,0,1,0);
	p_glRotatef(5*c_zrot+.5*sin(.5f*c_radius),0,0,1);
/////////////////////////////////////////////////////////////////////////////////
	p_glPushMatrix();
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[10]);
	xs_use(&c_Text[11]);
	p_glTranslatef(0,1.5,-35);
	p_glScalef(6,3,40);
	p_glRotatef(90,1,0,0);
	p_glTranslatef(0,.5,0);
	p_glColor4ub(255,255,255,255);
	c_drawquada(1,5);
	p_glPopMatrix();

	p_glPushMatrix();
	//p_glTranslatef(0,0,-35);//c_zeta-7.5);
	p_glTranslatef(0,1.5,-81.07+c_zeta*8.22);
	p_glScalef(5.5,1,3);
	p_glRotatef(90,1,0,0);
	//p_glTranslatef(0,.5,0);
	xs_use(&c_Text[9]);
	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	//p_glBlendFunc(GL_ONE,GL_ONE);
	p_glColor4f(.7,.7,.7,1);
	//p_glScalef(1.0/1.7,1.0/20,1.0/20);
	p_glRotatef(180,1,0,0);
	c_drawquad(1);
	p_glPopMatrix();
	p_glEnable(GL_DEPTH_TEST);
	//p_glDisable(GL_BLEND);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);



	for (int i=0; i<c_numpart; i++)			// GROUND
	{
	int sign1=1;
	for (int k=0; k<i; k++) sign1=-sign1;
	p_glLoadIdentity();
	p_glTranslatef(0,-5+.015*sin(30*c_zeta)+.015*sin(c_radius),0);
	p_glRotatef(5*c_xrot,1,0,0);
	p_glRotatef(5*c_yrot,0,1,0);
	p_glRotatef(5*c_zrot+.5*sin(.5f*c_radius),0,0,1);

	if ((i%2)==0) {if ((c_zeta*8.22/(30.0*c_ci[i]+30.0-3.0f*i))>.98f) c_ci[i]++;}
	else {if ((c_zeta*8.22/(30.0*c_ci[i]+30.0-3.0f*i))>1.07f) c_ci[i]++;}
	if (c_ci[i]<2) p_glTranslatef(sign1*2.0,5,-30+3*i-c_ci[i]*30+c_zeta*8.22);


	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);
	if (c_ci[i]<2)
	{
	p_glPushMatrix();				// TOP
	p_glScalef(-sign1,1,1);
	p_glTranslatef(2.6,.25,0);
	p_glRotatef(90,0,1,0);
	p_glRotatef(-90,1,0,0);
	int shade=0;
	for (int p=0; p<c_num; p++) if (c_fire [i][p].c_y <.25) shade++;
	p_glColor4ub(255,255,255,(unsigned char)(((int)((GLfloat)255)*((GLfloat)shade)/((GLfloat)c_num))));
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[6]);
	xs_use(&c_Text[7]);
	c_drawquad0 (10,2.75,2.6);
	p_glPopMatrix();

	p_glPushMatrix();				// SIDE
	p_glPushMatrix();
	p_glTranslatef(sign1*.4,-.1,0);
	p_glRotatef(90,0,1,0);
	p_glColor4ub(255,255,255,96);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	p_glDisable(GL_DEPTH_TEST);
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[8]);
	xs_use(&c_Text[9]);
	p_glRotatef(10.0f*((GLfloat)shade)/((GLfloat)c_num)*sin(c_radius/3),0,0,1);
	c_drawtrap(.35,.15,-.5+1.5*((GLfloat)shade)/((GLfloat)c_num));
	c_drawtrap(.05,0.2,2.0*((GLfloat)shade)/((GLfloat)c_num));
	p_glColor4ub(255,255,255,96);
	p_glRotatef(7.5f*((GLfloat)shade)/((GLfloat)c_num)*sin(c_radius/5),0,0,1);
	c_drawtrap(.35,.15,-.5+1.5*((GLfloat)shade)/((GLfloat)c_num));
	c_drawtrap(.05,.2,2.0*((GLfloat)shade)/((GLfloat)c_num));
	p_glEnable(GL_DEPTH_TEST);
	p_glPopMatrix();
	p_glEnable(GL_TEXTURE_2D);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);

	p_glDisable(GL_BLEND);
	c_drawcone(sign1,((GLfloat)shade)/((GLfloat)c_num));			// CONE


	p_glRotatef(-5*c_zrot,0,0,1);
	p_glRotatef(-5*c_yrot,0,1,0);
	p_glRotatef(-5*c_xrot,1,0,0);
	p_glColor4ub(255,255,255,128);
	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);
	p_glRotatef(10*i+c_radius*5,0,0,1);
	//p_glBindTexture(GL_TEXTURE_2D, c_texture[1]);
	xs_use(&c_Text[2]);
	c_drawquad(-.25+2*((GLfloat)shade)/((GLfloat)c_num));
					///////////////////////////////
					///////////////////////////////
					///////////////////////////////
																	// BRIGHT
	p_glPopMatrix();
//	p_glPushMatrix();	///////////////////////////////
					///////////////////////////////
					///////////////////////////////
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[0]);
	xs_use(&c_Text[1]);
	for (int p=0; p<c_num; p++)
	{
		p_glPushMatrix();
		p_glTranslatef(.1*(c_fire[i][p].amp*sin(c_fire[i][p].freq*c_radius+c_fire[i][p].phase)),c_fire[i][p].c_y,0);
		p_glColor4ub(c_fire[i][p].r,c_fire[i][p].g,c_fire[i][p].b,c_fire[i][p].a);
		p_glRotatef(-5*c_zrot,0,0,1);
		p_glRotatef(-5*c_yrot,0,1,0);
		p_glRotatef(-5*c_xrot,1,0,0);

		c_drawquad(c_fire[i][p].size*1.2);
		c_fire[i][p].c_y+=c_fire[i][p].spd/80;

		if (c_fire[i][p].size<.2)//&&((p%4)!=0))
		{
			if (c_fire[i][p].twice) c_fire[i][p].a-=2;
			else c_fire[i][p].a-=5;
		}
		else
		{
			c_fire[i][p].a-=1;
		}
		if (c_fire[i][p].a<0)
		{
			if (c_fire[i][p].size<.2)
			{
			if (c_fire[i][p].twice==false)
			{
			c_fire[i][p].size=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].freq=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].spd=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].amp=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].c_y=0.0f;
			c_fire[i][p].r=128+xs_rand()%128;
			c_fire[i][p].g=64+xs_rand()%64;
			c_fire[i][p].b=32+xs_rand()%32;
			c_fire[i][p].a=xs_rand()%255;
			c_fire[i][p].twice=true;
			}
			else
			{
			c_fire[i][p].a=128+xs_rand()%128;
			c_fire[i][p].spd=c_fire[i][p].spd/2;
			c_fire[i][p].twice=false;
			}
			}
			else
			{
			c_fire[i][p].size=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].freq=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].spd=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].amp=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].c_y=0.0f;
			c_fire[i][p].r=128+xs_rand()%128;
			c_fire[i][p].g=64+xs_rand()%64;
			c_fire[i][p].b=32+xs_rand()%32;
			c_fire[i][p].a=xs_rand()%255;
			c_fire[i][p].twice=true;
			}
		}

		p_glPopMatrix();
	}


	}




	else if(i<2)
	{
		int shade=0;
		int p;
	p_glScalef(2,2,2);
	p_glTranslatef(sign1*.75,3,-44+c_zeta*4.11);
	p_glEnable(GL_DEPTH_TEST);
	p_glPushMatrix();				// TOP
	p_glScalef(sign1,1,1);
	p_glTranslatef(0,-.25,-.4);
	for (p=0; p<c_num; p++) if (c_fire [i][p].c_y <.25) shade++;
	p_glColor4ub(255,255,255,(unsigned char)(((int)((GLfloat)255)*((GLfloat)shade)/((GLfloat)c_num))));
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[6]);
	xs_use(&c_Text[7]);
	c_drawquad(1);
	p_glPopMatrix();

	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);

	p_glPushMatrix();				// SIDE

	p_glRotatef(sign1*90,0,1,0);

								// SHADOW
	p_glPushMatrix();

	p_glTranslatef(sign1*.4,-.1,0);
	p_glRotatef(90,0,1,0);
	p_glColor4ub(255,255,255,96);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	p_glDisable(GL_DEPTH_TEST);
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[8]);
	xs_use(&c_Text[9]);
	p_glRotatef(10.0f*((GLfloat)shade)/((GLfloat)c_num)*sin(2*i+c_radius/3),0,0,1);
	c_drawtrap(.35,.15,-.5+1.5*((GLfloat)shade)/((GLfloat)c_num));
	c_drawtrap(.05,.2,1.0*((GLfloat)shade)/((GLfloat)c_num));
	p_glColor4ub(255,255,255,96);
	p_glRotatef(7.5f*((GLfloat)shade)/((GLfloat)c_num)*sin(2*i+c_radius/5),0,0,1);
	c_drawtrap(.35,.15,-.5+1.5*((GLfloat)shade)/((GLfloat)c_num));
	c_drawtrap(.05,.2,1.0*((GLfloat)shade)/((GLfloat)c_num));
	p_glEnable(GL_DEPTH_TEST);
	p_glPopMatrix();

	p_glEnable(GL_TEXTURE_2D);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);

	p_glDisable(GL_BLEND);
	c_drawcone(sign1,((GLfloat)shade)/((GLfloat)c_num));			// CONE

	p_glRotatef(-5*c_zrot,0,0,1);
	p_glRotatef(-5*c_yrot,0,1,0);
	p_glRotatef(-5*c_xrot,1,0,0);
	p_glColor4ub(255,255,255,128);
	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);

	p_glPushMatrix();
	p_glRotatef(10*i+sign1*c_radius*5,1,0,0);
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[1]);
	xs_use(&c_Text[2]);
	p_glRotatef(90,0,1,0);
	c_drawquad(-.25+2*((GLfloat)shade)/((GLfloat)c_num));
	p_glPopMatrix();
	p_glPopMatrix();

	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[0]);
	xs_use(&c_Text[1]);
	for (p=0; p<c_num; p++)
	{
		p_glPushMatrix();
		p_glTranslatef(.1*(c_fire[i][p].amp*sin(c_fire[i][p].freq*c_radius+c_fire[i][p].phase)),c_fire[i][p].c_y,0);
		p_glColor4ub(c_fire[i][p].r,c_fire[i][p].g,c_fire[i][p].b,c_fire[i][p].a);
		p_glRotatef(-5*c_zrot,0,0,1);
		p_glRotatef(-5*c_yrot,0,1,0);
		p_glRotatef(-5*c_xrot,1,0,0);

		c_drawquad(c_fire[i][p].size*1.2);
		c_fire[i][p].c_y+=c_fire[i][p].spd/80;

		if (c_fire[i][p].size<.2)
		{
			if (c_fire[i][p].twice) c_fire[i][p].a-=2;
			else c_fire[i][p].a-=5;
		}
		else
		{
			c_fire[i][p].a-=1;
		}
		if (c_fire[i][p].a<0)
		{
			if (c_fire[i][p].size<.2)
			{
			if (c_fire[i][p].twice==false)
			{
			c_fire[i][p].size=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].freq=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].spd=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].amp=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].c_y=0.0f;
			c_fire[i][p].r=128+xs_rand()%128;
			c_fire[i][p].g=64+xs_rand()%64;
			c_fire[i][p].b=32+xs_rand()%32;
			c_fire[i][p].a=xs_rand()%255;
			c_fire[i][p].twice=true;
			}
			else
			{
			c_fire[i][p].a=128+xs_rand()%128;
			c_fire[i][p].spd=c_fire[i][p].spd/2;
			c_fire[i][p].twice=false;
			}
			}
			else
			{
			c_fire[i][p].size=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].freq=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].spd=.0005*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].amp=.001*((GLfloat)(xs_rand()%1000));
			c_fire[i][p].c_y=0.0f;
			c_fire[i][p].r=128+xs_rand()%128;
			c_fire[i][p].g=64+xs_rand()%64;
			c_fire[i][p].b=32+xs_rand()%32;
			c_fire[i][p].a=xs_rand()%255;
			c_fire[i][p].twice=true;
			}
		}

		p_glPopMatrix();
	}
	}
	}

/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
	if(c_zeta<8)
	{
	p_glDisable(GL_DEPTH_TEST);
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[0]);
	xs_use(&c_Text[1]);
	if (c_maxnum<=97) c_maxnum=3*(int)(-c_radius-36.0f);
	if ((-c_radius>30.0f)&&(-c_radius<38.0f))
	{
		if (-c_radius<33.0f) c_maxnum=1; else c_maxnum=2;
	}
	for (int pp=0; pp<c_maxnum; pp++)
	{
		p_glLoadIdentity();
		p_glRotatef(5*c_yrot,0,1,0);
		p_glRotatef(5*c_xrot,1,0,0);
		p_glTranslatef((1-c_zeta/5.0f+c_parts[pp].amp)*cos(c_radius*2*c_parts[pp].freq+c_parts[pp].phase),
					 (1-c_zeta/5.0f+c_parts[pp].amp)*sin(c_radius*2*c_parts[pp].freq+c_parts[pp].phase),
					  c_parts[pp].c_y+c_zeta);
		//p_glColor4ub(c_parts[pp].r,c_parts[pp].g,c_parts[pp].b,c_parts[pp].a);

		if (c_parts[pp].a>=0) c_parts[pp].a=(int)(255.0f*((((GLfloat)c_parts[pp].a)/255.0f)-.01f*c_parts[pp].spd*c_factor));
		p_glColor4f(c_parts[pp].r/255.0f,c_parts[pp].g/255.0f,c_parts[pp].b/255.0f,c_parts[pp].a/255.0f);
		p_glRotatef(-5*c_xrot,1,0,0);
		p_glRotatef(-5*c_yrot,0,1,0);
		p_glRotatef(c_radius*75.0f*c_parts[pp].spd,0,0,1);
		if ((pp%3)==0) c_drawquad(.5*c_parts[pp].size);
		else if ((pp%3)==1) c_drawquad(.5*c_parts[pp].size+.25*c_parts[pp].size*sin(c_parts[pp].spd*c_radius*7.5f));
		else c_drawquad(.5*c_parts[pp].size+.25*c_parts[pp].size*sin(c_parts[pp].spd*c_radius*15.0f));
		if ((-c_radius>30.0f)&&(-c_radius<45.0f))
		{
			p_glPushMatrix();
			p_glRotatef(-c_radius*75.0f*c_parts[pp].spd,0,0,1);
			if (pp==1) c_drawquad(.25*c_parts[pp].size);
			else if (pp==0) c_drawquad(.25*c_parts[pp].size+.25*c_parts[pp].size*sin(c_parts[pp].spd*c_radius*7.5f));
			p_glPopMatrix();
		}
		c_parts[pp].c_y-=c_factor*c_parts[pp].spd/2.0f;
		if (c_parts[pp].a<0)//&&(c_zeta<6.0f))
		{
			c_parts[pp].size=.001*((GLfloat)(xs_rand()%1000));
			//c_parts[pp].spd=.001*((GLfloat)(xs_rand()%1000));
			c_parts[pp].phase=3.1415+.002*((GLfloat)(xs_rand()%1000));
			c_parts[pp].freq=.001*((GLfloat)(xs_rand()%1000));
			c_parts[pp].amp=.001*((GLfloat)(xs_rand()%1000));
			c_parts[pp].r=192+xs_rand()%15;
			c_parts[pp].g=192+xs_rand()%15;
			c_parts[pp].b=224+xs_rand()%31;
			c_parts[pp].a=192+xs_rand()%63;
			c_parts[pp].c_y=0.0f;
		}
	}
	}
	else if (c_zeta<10)
	{
		for (int pp=0; pp<c_maxnum; pp++)
		{
			if (c_zeta>9.0f) c_maxshd=1.0f-(c_zeta-9.0f);
			p_glLoadIdentity();
			p_glRotatef(5*c_zrot,0,0,1);
			p_glRotatef(5*c_yrot,0,1,0);
			p_glRotatef(5*c_xrot,1,0,0);
			p_glTranslatef((1-c_zeta/5.0f+c_parts[pp].amp)*cos(c_radius*2*c_parts[pp].freq+c_parts[pp].phase),
						 (1-c_zeta/5.0f+c_parts[pp].amp)*sin(c_radius*2*c_parts[pp].freq+c_parts[pp].phase),
						  c_parts[pp].c_y+c_zeta);
			p_glColor4f(c_parts[pp].r/255.0f,c_parts[pp].g/255.0f,c_parts[pp].b/255.0f,c_maxshd*c_parts[pp].a/255.0f);
			if (c_parts[pp].a>0) c_drawquad(.5*c_parts[pp].size);
			c_parts[pp].c_y-=c_factor*c_parts[pp].spd/4;
		}
	}

	if ((c_zeta>5.0f)&&(c_zeta<10.0f))
	{
	//p_glBindTexture(GL_TEXTURE_2D, c_Text[ure[0]);
	xs_use(&c_Text[1]);
	p_glLoadIdentity();
	p_glRotatef(5*c_zrot,0,0,1);
	p_glRotatef(5*c_yrot,0,1,0);
	p_glRotatef(5*c_xrot,1,0,0);
	p_glTranslatef(0,0,-5);
	if (c_zeta<9) p_glColor4f(1.0f,1.0f,1.0f,(c_zeta-5.0f)/3.0f);
	else p_glColor4f(1.0f,1.0f,1.0f,1.0f-(c_zeta-9.0f)*2);
	for(int c_ci=0; c_ci<4; c_ci++)
	{
		p_glRotatef((c_ci+1)*c_radius,0,0,1);
		c_drawquad(((c_ci+1)*((c_zeta-5.0f)/10.0f+(c_zeta-5.0f)/10.0f*sin(c_radius)*sin(c_radius)))/2.0f);
	}
	}

	if (c_fader)
	{
		p_glDisable(GL_DEPTH_TEST);
		p_glDisable(GL_TEXTURE_2D);
		p_glLoadIdentity();
		p_glTranslatef(0,0,-.1f);
		p_glColor4f(1.0f,1.0f,1.0f,(-c_radius-140.0f)/3.0f);
		c_drawquad(1);
		p_glEnable(GL_TEXTURE_2D);
		p_glEnable(GL_DEPTH_TEST);
	}


	if (((-c_radius>29.4)&&(-c_radius<31.4))||((-c_radius>108.5)&&(-c_radius<110.5)))
	{
		p_glDisable(GL_DEPTH_TEST);
		p_glDisable(GL_TEXTURE_2D);
		p_glLoadIdentity();
		p_glTranslatef(0,0,-.1f);
		if (-c_radius<31.4) p_glColor4f(1.0f,1.0f,1.0f,.5f-.5f*cos((-c_radius-29.4f)*3.1415f));
		else p_glColor4f(1.0f,1.0f,1.0f,.5f-.5f*cos((-c_radius-108.5)*3.1415f));
		c_drawquad(1);
		p_glEnable(GL_TEXTURE_2D);
		p_glEnable(GL_DEPTH_TEST);
	}


/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

	c_radius=-.0015f*(c_time);

	if (-c_radius>143.0f)
	{
		//************************* FINISH
		//c_Clean();
		return false;
	}
	/* Host presents the completed frame. */
	return true;
}
